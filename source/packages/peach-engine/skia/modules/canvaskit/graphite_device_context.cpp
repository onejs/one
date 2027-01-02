// CanvasKit's Graphite device context over plain C exports (no embind)
#include "modules/canvaskit/peach/frame-breakdown.h"
#include "modules/canvaskit/peach/canvaskit/canvaskit.h"
/*
 * Copyright 2018 Google LLC
 *
 * Use of this source code is governed by a BSD-style license that can be
 * found in the LICENSE file.
 */

#include "include/android/SkAnimatedImage.h"
#include "include/codec/SkAndroidCodec.h"
#include "include/codec/SkCodec.h"
#include "include/codec/SkEncodedImageFormat.h"
#include "include/core/SkBBHFactory.h"
#include "include/core/SkBlendMode.h"
#include "include/core/SkBlender.h"
#include "include/core/SkBlurTypes.h"
#include "include/core/SkCanvas.h"
#include "include/core/SkColor.h"
#include "include/core/SkColorFilter.h"
#include "include/core/SkColorSpace.h"
#include "include/core/SkData.h"
#include "include/core/SkImage.h"
#include "include/core/SkImageFilter.h"
#include "include/core/SkImageGenerator.h"
#include "include/core/SkImageInfo.h"
#include "include/core/SkM44.h"
#include "include/core/SkMaskFilter.h"
#include "include/core/SkPaint.h"
#include "include/core/SkPath.h"
#include "include/core/SkPathEffect.h"
#include "include/core/SkPathMeasure.h"
#include "include/core/SkPathUtils.h"
#include "include/core/SkPicture.h"
#include "include/core/SkPictureRecorder.h"
#include "include/core/SkPoint3.h"
#include "include/core/SkRRect.h"
#include "include/core/SkSamplingOptions.h"
#include "include/core/SkScalar.h"
#include "include/core/SkSerialProcs.h"
#include "include/core/SkShader.h"
#include "include/core/SkStream.h"
#include "include/core/SkString.h"
#include "include/core/SkStrokeRec.h"
#include "include/core/SkSurface.h"
#include "include/core/SkSurfaceProps.h"
#include "peach/paint/surface_snapshot.h"
#include "peach/core/pixel_surface.h"
#include "include/core/SkTextBlob.h"
#include "include/core/SkTypeface.h"
#include "include/core/SkTypes.h"
#include "include/core/SkVertices.h"
#include "include/effects/Sk1DPathEffect.h"
#include "include/effects/Sk2DPathEffect.h"
#include "include/effects/SkCornerPathEffect.h"
#include "include/effects/SkDashPathEffect.h"
#include "include/effects/SkDiscretePathEffect.h"
#include "include/effects/SkGradient.h"
#include "include/effects/SkImageFilters.h"
#include "include/effects/SkLumaColorFilter.h"
#include "include/effects/SkPerlinNoiseShader.h"
#include "include/effects/SkRuntimeEffect.h"
#include "include/effects/SkTrimPathEffect.h"
#include "include/encode/SkJpegEncoder.h"
#include "include/encode/SkPngEncoder.h"
#include "include/encode/SkWebpEncoder.h"
#include "include/private/SkOnce.h"
#include "include/utils/SkParsePath.h"
#include "include/utils/SkShadowUtils.h"
#include "src/core/SkChecksum.h"
#include "src/core/SkFloatBits.h"
#include "src/core/SkPathPriv.h"
#include "src/core/SkPathRaw.h"
#include "src/core/SkResourceCache.h"
#include "src/image/SkImage_Base.h"

#include <emscripten.h>
#include <emscripten/html5.h>
#include <cstdio>
#include <string>
#include <string_view>

#ifdef CK_ENABLE_WEBGL
#include "include/gpu/GpuTypes.h"
#include "include/gpu/ganesh/GrDirectContext.h"
#include "include/gpu/ganesh/GrExternalTextureGenerator.h"
#include "include/gpu/ganesh/SkImageGanesh.h"
#include "include/gpu/ganesh/SkSurfaceGanesh.h"
#include "src/gpu/ganesh/GrCaps.h"
#endif  // CK_ENABLE_WEBGL

#ifdef CK_ENABLE_WEBGL
#include "include/gpu/ganesh/GrBackendSurface.h"
#include "include/gpu/ganesh/GrTypes.h"
#include "include/gpu/ganesh/gl/GrGLBackendSurface.h"
#include "include/gpu/ganesh/gl/GrGLDirectContext.h"
#include "include/gpu/ganesh/gl/GrGLInterface.h"
#include "include/gpu/ganesh/gl/GrGLMakeWebGLInterface.h"
#include "include/gpu/ganesh/gl/GrGLTypes.h"
#include "src/gpu/RefCntedCallback.h"
#include "src/gpu/ganesh/GrProxyProvider.h"
#include "src/gpu/ganesh/GrRecordingContextPriv.h"
#include "src/gpu/ganesh/gl/GrGLDefines.h"

#include <GLES2/gl2.h>
#endif  // CK_ENABLE_WEBGL

#ifdef CK_ENABLE_WEBGPU
#include <webgpu/webgpu.h>
#include <webgpu/webgpu_cpp.h>
#include "include/gpu/graphite/BackendTexture.h"
#include "include/gpu/graphite/Context.h"
#include "include/gpu/graphite/ContextOptions.h"
#include "include/gpu/graphite/PrecompileContext.h"
#include "include/gpu/graphite/GraphiteTypes.h"
#include "include/gpu/graphite/Image.h"
#include "include/gpu/graphite/ImageProvider.h"
#include "include/gpu/graphite/Recorder.h"
#include "include/gpu/graphite/Recording.h"
#include "include/gpu/graphite/Surface.h"
#include "include/gpu/graphite/YUVABackendTextures.h"
#include "include/gpu/graphite/dawn/DawnBackendContext.h"
#include "include/gpu/graphite/dawn/DawnGraphiteTypes.h"
#include "src/gpu/graphite/ContextPriv.h"
#include "src/gpu/graphite/Caps.h"
#include "src/gpu/graphite/GlobalCache.h"
#include "src/gpu/graphite/GraphicsPipeline.h"
#include "src/gpu/graphite/GraphicsPipelineDesc.h"
#include "src/gpu/graphite/PipelineManager.h"
#include "src/gpu/graphite/RasterPathUtils.h"
#include "src/gpu/graphite/RasterTileKey.h"
#include "src/gpu/graphite/RecorderPriv.h"
#include "src/gpu/graphite/RenderPassDesc.h"
#include "src/gpu/graphite/ResourceCache.h"
#include "src/gpu/graphite/ResourceProvider.h"
#include "src/gpu/graphite/SerializationUtils.h"
#include "src/gpu/graphite/Surface_Graphite.h"
#include "src/gpu/graphite/dawn/DawnGraphicsPipeline.h"
#include "src/gpu/graphite/dawn/DawnGraphiteUtils.h"
#include "src/gpu/graphite/dawn/DawnQueueManager.h"
#include "src/gpu/graphite/dawn/DawnResourceProvider.h"
#include "src/gpu/graphite/dawn/DawnSharedContext.h"
#endif  // CK_ENABLE_WEBGPU

#include <chrono>
#include <cstdint>
#include <initializer_list>
#include <iterator>
#include <list>
#include <memory>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

#ifndef CK_NO_FONTS
#include "include/core/SkFont.h"
#include "include/core/SkFontMetrics.h"
#include "include/core/SkFontMgr.h"
#include "include/core/SkFontTypes.h"
#include "src/ports/SkTypeface_FreeType.h"
#ifdef CK_INCLUDE_PARAGRAPH
#include "modules/skparagraph/include/Paragraph.h"
#endif  // CK_INCLUDE_PARAGRAPH
#endif  // CK_NO_FONTS

#ifdef CK_INCLUDE_PATHOPS
#include "include/pathops/SkPathOps.h"
#endif

#if defined(CK_INCLUDE_RUNTIME_EFFECT)
#include "include/sksl/SkSLDebugTrace.h"
#include "src/sksl/SkSLCompiler.h"
#include "src/sksl/tracing/SkSLDebugTracePriv.h"
#if defined(CK_DEBUG_TRACE_JSON)
#include "tools/sksltrace/SkSLTraceUtils.h"
#endif
#endif

#ifndef CK_NO_FONTS
#include "include/ports/SkFontMgr_data.h"
#include "include/ports/SkFontMgr_empty.h"
#endif


#ifdef CK_ENABLE_WEBGPU

// strong definitions live in core-abi/gpu/web/direct_webgpu.cpp when linked for browser Graphite
extern "C" __attribute__((weak)) WGPUTexture peach_webgpu_canvas_texture(const void*) {
    return nullptr;
}
extern "C" __attribute__((weak)) void peach_webgpu_release(void*) {}
// native/peach/composite/graphite_backend.cpp: a stepped frame waiting for queue capacity resumes
// when the oldest submission completes
extern "C" void peach_graphite_submission_completed();

extern "C" int peach_browser_tree_present_borrowed(
        int handle, uint32_t width, uint32_t height, WGPUTexture backing);
extern "C" uint32_t peach_browser_tree_flags(int handle, uint32_t width, uint32_t height);
extern "C" int peach_browser_tree_compose_borrowed(
        int handle, WGPUCommandEncoder encoder, WGPUTexture target, double epoch, int* covered);
extern "C" int peach_browser_tree_compose_surface(
        int handle, WGPUCommandEncoder encoder, WGPUTexture target, double epoch,
        int preserveTarget, int forceRetained);
extern "C" void peach_browser_tree_after_submit();

// a wrapped texture's release: graphite drops its last use of the texture
// only after every recording, picture and command buffer that samples it is
// done, so this is when its owner may destroy it
EM_JS(void, graphiteTextureImageReleased, (int releaseId), {
    const releases = Module['textureImageReleases'];
    const release = releases.get(releaseId);
    releases.delete(releaseId);
    release();
});

static void releaseGraphiteTextureImage(void* context) {
    graphiteTextureImageReleased(static_cast<int>(reinterpret_cast<intptr_t>(context)));
}

#define GRAPHITE_STATS_FIELDS(F) \
    F(double, deviceIdentityChecks) \
    F(double, queueIdentityChecks) \
    F(bool, sameDeviceVerified) \
    F(bool, sameQueueVerified) \
    F(double, recordingSnapshots) \
    F(double, recorderSnapCpuMicros) \
    F(double, recordingInsertions) \
    F(double, recordingInsertionCpuMicros) \
    F(double, recordingSubmissions) \
    F(double, commandBufferFinishes) \
    F(double, commandBufferFinishCpuMicros) \
    F(double, queueSubmissions) \
    F(double, queueSubmissionCpuMicros) \
    F(double, encodedRenderPasses) \
    F(double, encodedRenderPassCommands) \
    F(double, encodedDrawCommands) \
    F(double, submitFailures) \
    F(double, cleanupRequests) \
    F(double, cleanupFreedBytes) \
    F(double, freeGpuResourcesCalls) \
    F(double, imageCacheHits) \
    F(double, imageCacheMisses) \
    F(double, imageCacheUploads) \
    F(double, imageCacheEvictions) \
    F(double, imageCacheBytes) \
    F(double, imageCacheEntries) \
    F(double, shaderModuleCreations) \
    F(double, renderPipelineCreations) \
    F(double, shaderModuleCreationCpuMicros) \
    F(double, renderPipelineCreationCpuMicros) \
    F(double, pipelineCacheHits) \
    F(double, pipelineCacheMisses) \
    F(double, precompiledPipelineHits) \
    F(double, capturedPipelines) \
    F(double, unserializablePipelines) \
    F(double, precompiledPipelinesLoaded) \
    F(double, precompiledPipelinesRejected) \
    F(double, asyncPipelineCompilesStarted) \
    F(double, asyncPipelineCompilesFinished) \
    F(double, asyncPipelineCompilesFailed) \
    F(double, asyncPipelineCompilesPending) \
    F(double, pendingPipelineFallbacks) \
    F(double, pipelineCreationCpuMicros) \
    F(double, currentBudgetedBytes) \
    F(double, contextCurrentBudgetedBytes) \
    F(double, contextCurrentPurgeableBytes) \
    F(double, recorderCurrentBudgetedBytes) \
    F(double, recorderCurrentPurgeableBytes) \
    F(double, currentPurgeableBytes) \
    F(double, maxBudgetedBytes) \
    F(double, contextMaxBudgetedBytes) \
    F(double, recorderMaxBudgetedBytes) \
    F(double, imageCacheMaxBytes) \
    F(double, submissionsCompleted) \
    F(double, submissionGpuLatencyMicros) \
    F(double, submissionGpuLatencyMaxMicros) \
    F(double, submissionsRetired) \
    F(double, submissionRetireLagMicros) \
    F(double, submissionRetireLagMaxMicros) \
    F(double, submissionGpuLatencyUnder1Ms) \
    F(double, submissionGpuLatencyUnder2Ms) \
    F(double, submissionGpuLatencyUnder4Ms) \
    F(double, submissionGpuLatencyUnder8Ms) \
    F(double, submissionGpuLatencyUnder17Ms) \
    F(double, submissionGpuLatencyUnder33Ms) \
    F(double, submissionGpuLatencyOver33Ms) \
    F(double, submissionDepthSamples) \
    F(double, submissionDepthSum) \
    F(double, submissionDepthMax) \
    F(double, submissionDepth0) \
    F(double, submissionDepth1) \
    F(double, submissionDepth2) \
    F(double, submissionDepth3) \
    F(double, submissionDepth4) \
    F(double, submissionDepth5) \
    F(double, submissionDepth6Plus) \
    F(double, insertCommandBufferSetupCpuMicros) \
    F(double, insertDeferredTargetSetupCpuMicros) \
    F(double, insertLazyProxyInstantiationCpuMicros) \
    F(double, insertAddCommandsCpuMicros) \
    F(double, replayBeginRenderPassCalls) \
    F(double, replayBeginRenderPassCpuMicros) \
    F(double, replayPipelineLookupCalls) \
    F(double, replayPipelineLookupCpuMicros) \
    F(double, replayTextureBindGroupCalls) \
    F(double, replayTextureBindGroupCpuMicros) \
    F(double, replayUniformBindGroupCalls) \
    F(double, replayUniformBindGroupCpuMicros) \
    F(double, replayDynamicBufferWriteCalls) \
    F(double, replayDynamicBufferWriteCpuMicros) \
    F(bool, replayInstrumentationEnabled) \
    F(bool, deviceLost)

struct GraphiteStats {
#define GRAPHITE_DECLARE_FIELD(type, name) type name = {};
    GRAPHITE_STATS_FIELDS(GRAPHITE_DECLARE_FIELD)
#undef GRAPHITE_DECLARE_FIELD
};

#define GRAPHITE_COUNT_FIELD(type, name) + 1
constexpr size_t kGraphiteStatsFieldCount = 0 GRAPHITE_STATS_FIELDS(GRAPHITE_COUNT_FIELD);
#undef GRAPHITE_COUNT_FIELD

struct GraphiteRecordingSubmission {
    bool submitted = false;
    int insertedRecordings = 0;
    // whole-shape masks the recording resampled, so the embedder repaints once motion stops
    int approximateMaskDraws = 0;
};

struct GraphitePresentBatch {
    int mask;
    int visibleMask;
    double epochMs;
    wgpu::CommandBuffer commands;
    int presented = -1;
    int copies = 0;

    void encode();
};

struct GraphiteOutstandingSubmissionPoll {
    double outstandingDepth = 0;
    double submissionsCompleted = 0;
    double submissionsRetired = 0;
    bool deviceLost = false;
};

struct GraphiteProfileMaxima {
    double submissionGpuLatencyMaxMicros = 0;
    double submissionRetireLagMaxMicros = 0;
    double submissionDepthMax = 0;
};

struct GraphiteStatsCounters {
    uint64_t deviceIdentityChecks = 0;
    uint64_t queueIdentityChecks = 0;
    bool sameDeviceVerified = false;
    bool sameQueueVerified = false;
    uint64_t recordingSnapshots = 0;
    uint64_t recorderSnapCpuMicros = 0;
    uint64_t recordingInsertions = 0;
    uint64_t recordingInsertionCpuMicros = 0;
    uint64_t recordingSubmissions = 0;
    uint64_t commandBufferFinishes = 0;
    uint64_t commandBufferFinishCpuMicros = 0;
    uint64_t queueSubmissions = 0;
    uint64_t queueSubmissionCpuMicros = 0;
    uint64_t encodedRenderPasses = 0;
    uint64_t encodedRenderPassCommands = 0;
    uint64_t encodedDrawCommands = 0;
    uint64_t submitFailures = 0;
    uint64_t cleanupRequests = 0;
    uint64_t cleanupFreedBytes = 0;
    uint64_t freeGpuResourcesCalls = 0;
    uint64_t imageCacheHits = 0;
    uint64_t imageCacheMisses = 0;
    uint64_t imageCacheUploads = 0;
    uint64_t imageCacheEvictions = 0;
    uint64_t imageCacheBytes = 0;
    uint64_t imageCacheEntries = 0;
    uint64_t shaderModuleCreations = 0;
    uint64_t renderPipelineCreations = 0;
    uint64_t shaderModuleCreationCpuMicros = 0;
    uint64_t renderPipelineCreationCpuMicros = 0;
    uint64_t pipelineCacheHits = 0;
    uint64_t pipelineCacheMisses = 0;
    uint64_t precompiledPipelineHits = 0;
    uint64_t unserializablePipelines = 0;
    uint64_t precompiledPipelinesLoaded = 0;
    uint64_t precompiledPipelinesRejected = 0;
    uint64_t asyncPipelineCompilesStarted = 0;
    uint64_t asyncPipelineCompilesFinished = 0;
    uint64_t asyncPipelineCompilesFailed = 0;
    uint64_t asyncPipelineCompilesPending = 0;
    uint64_t pendingPipelineFallbacks = 0;
    uint64_t pipelineCreationCpuMicros = 0;
    // per-submission GPU-side accounting. gpu latency is queue-submit to submitted-work-done
    // callback; retire lag is that callback to the client noticing, which bounds how much of the
    // first number is worker event-loop delay rather than GPU time.
    uint64_t submissionsCompleted = 0;
    uint64_t submissionGpuLatencyMicros = 0;
    uint64_t submissionGpuLatencyMaxMicros = 0;
    uint64_t submissionsRetired = 0;
    uint64_t submissionRetireLagMicros = 0;
    uint64_t submissionRetireLagMaxMicros = 0;
    // latency histogram against the 120Hz frame budget
    uint64_t submissionGpuLatencyUnder1Ms = 0;
    uint64_t submissionGpuLatencyUnder2Ms = 0;
    uint64_t submissionGpuLatencyUnder4Ms = 0;
    uint64_t submissionGpuLatencyUnder8Ms = 0;
    uint64_t submissionGpuLatencyUnder17Ms = 0;
    uint64_t submissionGpuLatencyUnder33Ms = 0;
    uint64_t submissionGpuLatencyOver33Ms = 0;
    // outstanding-submission depth sampled at each submit, before the new one joins the queue
    uint64_t submissionDepthSamples = 0;
    uint64_t submissionDepthSum = 0;
    uint64_t submissionDepthMax = 0;
    // full depth histogram, so a bounded-in-flight cap can be priced against the frame
    // production it would have blocked rather than guessed at from a mean.
    uint64_t submissionDepth0 = 0;
    uint64_t submissionDepth1 = 0;
    uint64_t submissionDepth2 = 0;
    uint64_t submissionDepth3 = 0;
    uint64_t submissionDepth4 = 0;
    uint64_t submissionDepth5 = 0;
    uint64_t submissionDepth6Plus = 0;
    // Context::insertRecording subphases
    uint64_t insertCommandBufferSetupCpuMicros = 0;
    uint64_t insertDeferredTargetSetupCpuMicros = 0;
    uint64_t insertLazyProxyInstantiationCpuMicros = 0;
    uint64_t insertAddCommandsCpuMicros = 0;
    // command-buffer replay subphases, only populated while replay instrumentation is enabled
    uint64_t replayBeginRenderPassCalls = 0;
    uint64_t replayBeginRenderPassCpuMicros = 0;
    uint64_t replayPipelineLookupCalls = 0;
    uint64_t replayPipelineLookupCpuMicros = 0;
    uint64_t replayTextureBindGroupCalls = 0;
    uint64_t replayTextureBindGroupCpuMicros = 0;
    uint64_t replayUniformBindGroupCalls = 0;
    uint64_t replayUniformBindGroupCpuMicros = 0;
    uint64_t replayDynamicBufferWriteCalls = 0;
    uint64_t replayDynamicBufferWriteCpuMicros = 0;
    bool replayInstrumentationEnabled = false;
    bool deviceLost = false;
};

struct GraphiteImageCacheKey {
    peach_pixel_surface::Reference source;
    bool mipmapped = false;
    SkIRect tile = SkIRect::MakeEmpty();

    bool operator==(const GraphiteImageCacheKey&) const = default;
};

struct GraphiteImageCacheKeyHash {
    size_t operator()(const GraphiteImageCacheKey& key) const {
        if (key.source.scope) {
            return SkGoodHash{}(key.source);
        }
        const size_t id =
                (static_cast<size_t>(key.source.slot) << 1) | static_cast<size_t>(key.mipmapped);
        return key.tile.isEmpty() ? id : id ^ SkGoodHash{}(key.tile);
    }
};

struct PixelSurfaceSlotKey {
    uint64_t scope = 0;
    uint32_t slot = 0;
    bool mipmapped = false;

    bool operator==(const PixelSurfaceSlotKey&) const = default;
};

struct PixelSurfaceSlotKeyHash {
    size_t operator()(const PixelSurfaceSlotKey& key) const {
        const size_t h1 = std::hash<uint64_t>{}(key.scope);
        const size_t h2 = (static_cast<size_t>(key.slot) << 1) | static_cast<size_t>(key.mipmapped);
        return h1 ^ (h2 + 0x9e3779b97f4a7c15ULL + (h1 << 6) + (h1 >> 2));
    }
};

class GraphiteImageProvider final : public skgpu::graphite::ImageProvider {
public:
    explicit GraphiteImageProvider(GraphiteStatsCounters* counters) : fCounters(counters) {}

    sk_sp<SkImage> findOrCreate(skgpu::graphite::Recorder* recorder,
                                const SkImage* image,
                                SkImage::RequiredProperties properties) override {
        if (!recorder || !image) {
            return nullptr;
        }

        // A caller-owned live texture can change without changing its SkImage unique ID. Keep
        // those images out of this immutable CPU-image cache.
        if (image->isTextureBacked()) {
            return SkImages::TextureFromImage(recorder, image, properties);
        }

        const skgpu::graphite::RasterTileKey raster(image);
        return this->findOrCreate({{0, raster.id, 0}, properties.fMipmapped, raster.tile}, [&] {
            return SkImages::TextureFromImage(recorder, image, properties);
        });
    }

    template <typename CreateImage>
    sk_sp<SkImage> findOrCreate(const GraphiteImageCacheKey& key, CreateImage&& createImage) {
        auto cached = fImages.find(key);
        if (cached != fImages.end()) {
            ++fCounters->imageCacheHits;
            auto entry = cached->second;
            entry->used = {};
            fLru.splice(fLru.begin(), fLru, entry);
            return entry->image;
        }

        ++fCounters->imageCacheMisses;
        sk_sp<SkImage> textureImage = createImage();
        if (!textureImage) {
            return nullptr;
        }

        ++fCounters->imageCacheUploads;
        const size_t bytes = textureImage->textureSize();
        fLru.push_front({key, textureImage, bytes, {}});
        // each shared pixel surface slot holds one live revision at a time;
        // drop any superseded revision immediately so recycled slots never pin old GPU textures.
        if (key.source.scope) {
            const PixelSurfaceSlotKey slotKey{key.source.scope, key.source.slot, key.mipmapped};
            if (auto prev = fLatestSlot.find(slotKey); prev != fLatestSlot.end()) {
                this->evict(prev->second);
            }
            fLatestSlot[slotKey] = fLru.begin();
        }
        fImages.emplace(key, fLru.begin());
        fCounters->imageCacheBytes += bytes;
        this->trim();
        return textureImage;
    }

    void releaseRaster(uint32_t id) {
        // recordings still own any textures they sample until the GPU is done.
        for (bool mipmapped : {false, true}) {
            auto found = fImages.find({{0, id, 0}, mipmapped});
            if (found != fImages.end()) this->evict(found->second);
        }
    }

    void setMaxBytes(size_t maxBytes) {
        fMaxBytes = maxBytes;
        this->trim();
    }

    size_t maxBytes() const { return fMaxBytes; }

    void purgeUnused(std::chrono::milliseconds age) {
        // perf: small raster uploads held 47 MiB on a phone for 16 MiB of pixels.
        // stamp the touched prefix once per sweep instead of reading a clock per draw.
        const auto now = Clock::now();
        for (auto& entry : fLru) {
            if (entry.used != Clock::time_point{}) break;
            entry.used = now;
        }
        while (!fLru.empty() && now - fLru.back().used >= age) {
            this->evict(std::prev(fLru.end()));
        }
    }

    void clear() {
        fImages.clear();
        fLatestSlot.clear();
        fLru.clear();
        fCounters->imageCacheBytes = 0;
        fCounters->imageCacheEntries = 0;
    }

private:
    static constexpr size_t kMaxEntries = 1024;

    using Clock = std::chrono::steady_clock;
    struct Entry {
        GraphiteImageCacheKey key;
        sk_sp<SkImage> image;
        size_t bytes;
        Clock::time_point used;
    };
    using Position = std::list<Entry>::iterator;

    void evict(Position entry) {
        const auto& key = entry->key;
        if (key.source.scope) {
            fLatestSlot.erase({key.source.scope, key.source.slot, key.mipmapped});
        }
        fCounters->imageCacheBytes -= entry->bytes;
        ++fCounters->imageCacheEvictions;
        fImages.erase(key);
        fLru.erase(entry);
        fCounters->imageCacheEntries = fLru.size();
    }

    void trim() {
        while (fLru.size() > 1 &&
               (fLru.size() > kMaxEntries || fCounters->imageCacheBytes > fMaxBytes)) {
            this->evict(std::prev(fLru.end()));
        }
        fCounters->imageCacheEntries = fImages.size();
    }

    GraphiteStatsCounters* fCounters;
    size_t fMaxBytes = 64 * (1 << 20);
    std::list<Entry> fLru;
    std::unordered_map<GraphiteImageCacheKey, Position, GraphiteImageCacheKeyHash> fImages;
    std::unordered_map<PixelSurfaceSlotKey, Position, PixelSurfaceSlotKeyHash> fLatestSlot;
};

static void appendJsonString(std::string& out, std::string_view text) {
    out.push_back('"');
    for (unsigned char ch : text) {
        if (ch == '"' || ch == '\\') {
            out.push_back('\\');
            out.push_back(static_cast<char>(ch));
        } else if (ch < 0x20) {
            char escaped[8];
            std::snprintf(escaped, sizeof escaped, "\\u%04x", ch);
            out.append(escaped);
        } else {
            out.push_back(static_cast<char>(ch));
        }
    }
    out.push_back('"');
}

// One resource cache's non-purgeable set, serialized as JSON. `heldByGpu` bytes are pinned by a
// submission the GPU has not reported finished; `heldByClient` bytes are pinned by an sk_sp the
// engine still holds. Bytes in neither column are in the cache's return queue, between states.
static void appendResidencyPoolJson(
        std::string& out,
        const skgpu::graphite::ResourceCache::NonpurgeableReport& report) {
    out.append("{\"buckets\":[");
    for (size_t index = 0; index < report.fBuckets.size(); ++index) {
        if (index > 0) out.push_back(',');
        const auto& bucket = report.fBuckets[index];
        out.append("{\"type\":");
        appendJsonString(out, bucket.fType ? bucket.fType : "");
        out.append(",\"label\":");
        appendJsonString(out, bucket.fLabel);
        char numbers[256];
        std::snprintf(numbers,
                      sizeof numbers,
                      ",\"count\":%.0f,\"bytes\":%.0f,\"bytesHeldByGpu\":%.0f,"
                      "\"bytesHeldByClient\":%.0f,\"bytesHeldByBoth\":%.0f,"
                      "\"bytesUnreferenced\":%.0f}",
                      static_cast<double>(bucket.fCount),
                      static_cast<double>(bucket.fBytes),
                      static_cast<double>(bucket.fBytesHeldByGpuOnly),
                      static_cast<double>(bucket.fBytesHeldByClientOnly),
                      static_cast<double>(bucket.fBytesHeldByBoth),
                      static_cast<double>(bucket.fBytesUnreferenced));
        out.append(numbers);
    }
    char summary[256];
    std::snprintf(summary,
                  sizeof summary,
                  "],\"nonpurgeableBytes\":%.0f,\"purgeableBytes\":%.0f,"
                  "\"budgetedBytes\":%.0f,\"maxBytes\":%.0f,"
                  "\"nonpurgeableCount\":%.0f,\"purgeableCount\":%.0f}",
                  static_cast<double>(report.fNonpurgeableBytes),
                  static_cast<double>(report.fPurgeableBytes),
                  static_cast<double>(report.fBudgetedBytes),
                  static_cast<double>(report.fMaxBytes),
                  static_cast<double>(report.fNonpurgeableCount),
                  static_cast<double>(report.fPurgeableCount));
    out.append(summary);
}

// the device context the native frame (peach/frame/frame.cpp) submits through
struct GraphiteDeviceContext;
static GraphiteDeviceContext* gFrameDevice = nullptr;
static bool gConstrainedMemory = false;

struct GraphiteDeviceContext {
    static constexpr size_t kDefaultDeviceBudget = 256 * (1 << 20);
    static constexpr size_t kContextBudgetNumerator = 1;
    static constexpr size_t kBudgetDenominator = 2;
    static constexpr size_t kConstrainedContextBudgetCap = 20 * (1 << 20);
    // holds what an animating screen draws through beside the layers it keeps. below that every frame
    // destroys and remakes full-screen textures, and webkit keeps charging for the destroyed ones.
    static constexpr size_t kConstrainedRecorderBudgetCap = 160 * (1 << 20);
    static constexpr size_t kConstrainedImageProviderCap = 16 * (1 << 20);
    wgpu::Device device;
    wgpu::Queue queue;
    std::unique_ptr<skgpu::graphite::Context> context;
    std::unique_ptr<skgpu::graphite::Recorder> recorder;
    sk_sp<GraphiteImageProvider> imageProvider;
    GraphiteStatsCounters counters;
    GraphiteProfileMaxima profileMaxima;
    bool reuseGlassCaptures = false;
    bool roundGlassFields = false;
    bool constrainedMemory = false;
    size_t lastTotalBudgetBytes = kDefaultDeviceBudget;
    bool profileMeasurementActive = false;
    bool destroyed = false;
    bool recordingInFlight = false;
    // every Pipeline Graphite adds to its cache, in the serialized form
    // ContextOptions hands us. a capture run collects these so a build step can
    // ship them and a later startup precompiles instead of compiling on a frame
    // the user is watching. serializedCapture backs the bytes handed to JS.
    std::vector<sk_sp<SkData>> capturedPipelines;
    std::vector<sk_sp<SkData>> acceptedPrecompiledPipelines;
    sk_sp<SkData> serializedCapture;
    std::string serializedResidency;
    wgpu::Buffer warmBuffer;
    wgpu::Texture warmSampledTexture;
    wgpu::TextureView warmSampledView;
    wgpu::Sampler warmSampler;
    struct WarmAttachment {
        wgpu::TextureFormat format = wgpu::TextureFormat::Undefined;
        uint32_t sampleCount = 0;
        wgpu::Texture texture;
        wgpu::TextureView view;
    };
    std::vector<WarmAttachment> warmAttachments;
    struct FrameBacking {
        wgpu::Texture texture;
        const skgpu::graphite::TextureProxy* target = nullptr;
        uint32_t width = 0;
        uint32_t height = 0;
        void* canvasContext = nullptr;
        // a display the backend owns lends its context for the frame
        bool borrowedContext = false;
        int browserTree = 0;
        int surfaceRole = 0;

        void reset() {
            texture = nullptr;
            target = nullptr;
            width = 0;
            height = 0;
            if (canvasContext && !borrowedContext) peach_webgpu_release(canvasContext);
            canvasContext = nullptr;
            borrowedContext = false;
            browserTree = 0;
            surfaceRole = 0;
        }
    };
    static constexpr int kMaxFrameBackings = 8;
    FrameBacking frameBackings[kMaxFrameBackings];
    int coveredTree = 0;
    bool unifiedOnOverlay = false;
    int unifiedQuietFrames = 0;
    int unifiedTargetTree = 0;
    int unifiedCoveredTrees[2] = {0, 0};
    // canvases that hold one tree's picture and nothing else. a browser may replace a canvas
    // texture once the compositor step returns, so they live only while one is open.
    struct PresentedCanvas {
        int tree = 0;
        wgpu::Texture texture;
    };
    PresentedCanvas presentedCanvases[kMaxFrameBackings];
    bool stepOpen = false;
    void forgetPresentedCanvases() {
        for (auto& canvas : presentedCanvases) canvas = {};
    }
    int lastPresentCopies = 0;
    double frameResult[4];
    double frameStats[kGraphiteStatsFieldCount];

    static size_t contextBudgetFor(size_t totalBytes) {
        return totalBytes * kContextBudgetNumerator / kBudgetDenominator;
    }

    static size_t recorderBudgetFor(size_t totalBytes) {
        return totalBytes - contextBudgetFor(totalBytes);
    }

    static size_t effectiveContextBudgetFor(size_t totalBytes, bool constrained) {
        const size_t base = contextBudgetFor(totalBytes);
        return constrained ? std::min(base, kConstrainedContextBudgetCap) : base;
    }

    static size_t effectiveRecorderBudgetFor(size_t totalBytes, bool constrained) {
        const size_t base = recorderBudgetFor(totalBytes);
        return constrained ? std::min(base, kConstrainedRecorderBudgetCap) : base;
    }

    static size_t effectiveImageProviderBudgetFor(size_t totalBytes, bool constrained) {
        const size_t base = recorderBudgetFor(totalBytes);
        return constrained ? std::min(base, kConstrainedImageProviderCap) : base;
    }

    ~GraphiteDeviceContext() { this->destroy(); }

    void destroy() {
        if (destroyed) {
            return;
        }
        destroyed = true;
        if (gFrameDevice == this) {
            gFrameDevice = nullptr;
        }
        if (imageProvider) {
            imageProvider->clear();
        }
        recorder.reset();
        imageProvider.reset();
        context.reset();
        warmBuffer = nullptr;
        warmSampledView = nullptr;
        warmSampledTexture = nullptr;
        warmSampler = nullptr;
        for (auto& entry : warmAttachments) {
            if (entry.texture) entry.texture.Destroy();
        }
        warmAttachments.clear();
        for (auto& backing : frameBackings) {
            backing.reset();
        }
        queue = nullptr;
        device = nullptr;
    }

    void recordDawnEvent(skgpu::graphite::DawnInstrumentationEvent event,
                         uint64_t cpuMicros,
                         uint64_t count) {
        if (event == skgpu::graphite::DawnInstrumentationEvent::kShaderModuleCreated) {
            ++counters.shaderModuleCreations;
            counters.shaderModuleCreationCpuMicros += cpuMicros;
            counters.pipelineCreationCpuMicros += cpuMicros;
        } else if (event == skgpu::graphite::DawnInstrumentationEvent::kRenderPipelineCreated) {
            ++counters.renderPipelineCreations;
            counters.renderPipelineCreationCpuMicros += cpuMicros;
            counters.pipelineCreationCpuMicros += cpuMicros;
        } else if (event ==
                   skgpu::graphite::DawnInstrumentationEvent::kRenderPipelineAsyncStarted) {
            ++counters.asyncPipelineCompilesStarted;
            ++counters.asyncPipelineCompilesPending;
        } else if (event ==
                   skgpu::graphite::DawnInstrumentationEvent::kRenderPipelineAsyncFinished) {
            ++counters.asyncPipelineCompilesFinished;
            SkASSERT(counters.asyncPipelineCompilesPending > 0);
            --counters.asyncPipelineCompilesPending;
        } else if (event ==
                   skgpu::graphite::DawnInstrumentationEvent::kRenderPipelineAsyncFailed) {
            ++counters.asyncPipelineCompilesFailed;
            SkASSERT(counters.asyncPipelineCompilesPending > 0);
            --counters.asyncPipelineCompilesPending;
        } else if (event ==
                   skgpu::graphite::DawnInstrumentationEvent::kRenderPipelineSyncFallback) {
            ++counters.pendingPipelineFallbacks;
        } else if (event == skgpu::graphite::DawnInstrumentationEvent::kCommandBufferFinished) {
            counters.commandBufferFinishes += count;
            counters.commandBufferFinishCpuMicros += cpuMicros;
        } else if (event == skgpu::graphite::DawnInstrumentationEvent::kQueueSubmitted) {
            counters.queueSubmissions += count;
            counters.queueSubmissionCpuMicros += cpuMicros;
        } else if (event == skgpu::graphite::DawnInstrumentationEvent::kRenderPassEncoded) {
            counters.encodedRenderPasses += count;
        } else if (event ==
                   skgpu::graphite::DawnInstrumentationEvent::kRenderPassCommandEncoded) {
            counters.encodedRenderPassCommands += count;
        } else if (event == skgpu::graphite::DawnInstrumentationEvent::kDrawCommandEncoded) {
            counters.encodedDrawCommands += count;
        } else if (event == skgpu::graphite::DawnInstrumentationEvent::kSubmissionCompleted) {
            ++counters.submissionsCompleted;
            peach_graphite_submission_completed();
            // count is 0 for a submission made with cpu timing off: it completed, but carries
            // no latency sample.
            if (count == 0) {
                return;
            }
            counters.submissionGpuLatencyMicros += cpuMicros;
            if (cpuMicros > counters.submissionGpuLatencyMaxMicros) {
                counters.submissionGpuLatencyMaxMicros = cpuMicros;
            }
            if (cpuMicros < 1000) {
                ++counters.submissionGpuLatencyUnder1Ms;
            } else if (cpuMicros < 2000) {
                ++counters.submissionGpuLatencyUnder2Ms;
            } else if (cpuMicros < 4000) {
                ++counters.submissionGpuLatencyUnder4Ms;
            } else if (cpuMicros < 8333) {
                ++counters.submissionGpuLatencyUnder8Ms;
            } else if (cpuMicros < 16667) {
                ++counters.submissionGpuLatencyUnder17Ms;
            } else if (cpuMicros < 33333) {
                ++counters.submissionGpuLatencyUnder33Ms;
            } else {
                ++counters.submissionGpuLatencyOver33Ms;
            }
        } else if (event == skgpu::graphite::DawnInstrumentationEvent::kSubmissionRetired) {
            ++counters.submissionsRetired;
            if (count == 0) {
                return;
            }
            counters.submissionRetireLagMicros += cpuMicros;
            if (cpuMicros > counters.submissionRetireLagMaxMicros) {
                counters.submissionRetireLagMaxMicros = cpuMicros;
            }
        } else if (event == skgpu::graphite::DawnInstrumentationEvent::kSubmissionDepth) {
            ++counters.submissionDepthSamples;
            counters.submissionDepthSum += count;
            if (count > counters.submissionDepthMax) {
                counters.submissionDepthMax = count;
            }
            switch (count) {
                case 0: ++counters.submissionDepth0; break;
                case 1: ++counters.submissionDepth1; break;
                case 2: ++counters.submissionDepth2; break;
                case 3: ++counters.submissionDepth3; break;
                case 4: ++counters.submissionDepth4; break;
                case 5: ++counters.submissionDepth5; break;
                default: ++counters.submissionDepth6Plus; break;
            }
        } else if (event ==
                   skgpu::graphite::DawnInstrumentationEvent::kInsertCommandBufferSetup) {
            counters.insertCommandBufferSetupCpuMicros += cpuMicros;
        } else if (event ==
                   skgpu::graphite::DawnInstrumentationEvent::kInsertDeferredTargetSetup) {
            counters.insertDeferredTargetSetupCpuMicros += cpuMicros;
        } else if (event ==
                   skgpu::graphite::DawnInstrumentationEvent::kInsertLazyProxyInstantiation) {
            counters.insertLazyProxyInstantiationCpuMicros += cpuMicros;
        } else if (event == skgpu::graphite::DawnInstrumentationEvent::kInsertAddCommands) {
            counters.insertAddCommandsCpuMicros += cpuMicros;
        } else if (event == skgpu::graphite::DawnInstrumentationEvent::kReplayBeginRenderPass) {
            ++counters.replayBeginRenderPassCalls;
            counters.replayBeginRenderPassCpuMicros += cpuMicros;
        } else if (event == skgpu::graphite::DawnInstrumentationEvent::kReplayPipelineLookup) {
            ++counters.replayPipelineLookupCalls;
            counters.replayPipelineLookupCpuMicros += cpuMicros;
        } else if (event == skgpu::graphite::DawnInstrumentationEvent::kReplayTextureBindGroup) {
            ++counters.replayTextureBindGroupCalls;
            counters.replayTextureBindGroupCpuMicros += cpuMicros;
        } else if (event == skgpu::graphite::DawnInstrumentationEvent::kReplayUniformBindGroup) {
            ++counters.replayUniformBindGroupCalls;
            counters.replayUniformBindGroupCpuMicros += cpuMicros;
        } else if (event == skgpu::graphite::DawnInstrumentationEvent::kReplayDynamicBufferWrite) {
            ++counters.replayDynamicBufferWriteCalls;
            counters.replayDynamicBufferWriteCpuMicros += cpuMicros;
        }
        if (!profileMeasurementActive) {
            return;
        }
        if (event == skgpu::graphite::DawnInstrumentationEvent::kSubmissionCompleted) {
            profileMaxima.submissionGpuLatencyMaxMicros = std::max(
                    profileMaxima.submissionGpuLatencyMaxMicros,
                    static_cast<double>(cpuMicros));
        } else if (event == skgpu::graphite::DawnInstrumentationEvent::kSubmissionRetired) {
            profileMaxima.submissionRetireLagMaxMicros = std::max(
                    profileMaxima.submissionRetireLagMaxMicros,
                    static_cast<double>(cpuMicros));
        } else if (event == skgpu::graphite::DawnInstrumentationEvent::kSubmissionDepth) {
            profileMaxima.submissionDepthMax = std::max(
                    profileMaxima.submissionDepthMax,
                    static_cast<double>(count));
        }
    }

    // one buffer holding every captured Pipeline key, framed as a u32 count
    // followed by u32-length-prefixed records. Skia versions the records
    // themselves and rejects incompatible ones on the way back in, so this
    // frame only has to delimit them.
    sk_sp<SkData> capturePipelineBlobs() {
        return framePipelineBlobs({&acceptedPrecompiledPipelines, &capturedPipelines});
    }

    sk_sp<SkData> framePipelineBlobs(
            std::initializer_list<const std::vector<sk_sp<SkData>>*> groups) {
        size_t total = sizeof(uint32_t);
        uint32_t count = 0;
        for (const std::vector<sk_sp<SkData>>* group : groups) {
            for (const sk_sp<SkData>& blob : *group) {
                total += sizeof(uint32_t) + blob->size();
                ++count;
            }
        }
        serializedCapture = SkData::MakeUninitialized(total);
        uint8_t* cursor = static_cast<uint8_t*>(serializedCapture->writable_data());
        memcpy(cursor, &count, sizeof(count));
        cursor += sizeof(count);
        for (const std::vector<sk_sp<SkData>>* group : groups) {
            for (const sk_sp<SkData>& blob : *group) {
                const uint32_t size = static_cast<uint32_t>(blob->size());
                memcpy(cursor, &size, sizeof(size));
                cursor += sizeof(size);
                memcpy(cursor, blob->data(), size);
                cursor += size;
            }
        }
        return serializedCapture;
    }

    // load a previously captured set. Skia rejects a record written by an
    // incompatible Skia. count accepted and rejected records so the client can
    // refuse a stale or silently useless artifact.
    int precompilePipelines(uintptr_t dataPtr, size_t length) {
        if (destroyed || !context || length < sizeof(uint32_t)) {
            return 0;
        }
        std::unique_ptr<skgpu::graphite::PrecompileContext> precompileContext =
                context->makePrecompileContext();
        if (!precompileContext) {
            return 0;
        }
        const uint8_t* cursor = reinterpret_cast<const uint8_t*>(dataPtr);
        const uint8_t* end = cursor + length;
        uint32_t count = 0;
        memcpy(&count, cursor, sizeof(count));
        cursor += sizeof(count);
        int loaded = 0;
        for (uint32_t index = 0; index < count; ++index) {
            if (static_cast<size_t>(end - cursor) < sizeof(uint32_t)) {
                break;
            }
            uint32_t size = 0;
            memcpy(&size, cursor, sizeof(size));
            cursor += sizeof(size);
            if (size == 0 || static_cast<size_t>(end - cursor) < size) {
                break;
            }
            sk_sp<SkData> pipelineData = SkData::MakeWithCopy(cursor, size);
            if (precompileContext->precompile(pipelineData)) {
                static_cast<skgpu::graphite::DawnResourceProvider*>(
                        context->priv().resourceProvider())
                        ->precompileResolveBlitPipelines(pipelineData.get());
                ++loaded;
                ++counters.precompiledPipelinesLoaded;
                acceptedPrecompiledPipelines.push_back(std::move(pipelineData));
            } else {
                ++counters.precompiledPipelinesRejected;
            }
            cursor += size;
        }
        return loaded;
    }

    skgpu::UniqueKey pipelineKey(const uint8_t* bytes, size_t size,
                                skgpu::graphite::RenderPassDesc* pass) {
        auto* shared = context->priv().sharedContext();
        skgpu::graphite::GraphicsPipelineDesc pipeline;
        auto data = SkData::MakeWithoutCopy(bytes, size);
        if (!skgpu::graphite::DataToPipelineDesc(shared->caps(), shared->shaderCodeDictionary(),
                                                data.get(), &pipeline, pass)) {
            return {};
        }
        return shared->caps()->makeGraphicsPipelineKey(pipeline, *pass);
    }

    sk_sp<skgpu::graphite::GraphicsPipeline> readyPipeline(
            const uint8_t* bytes, size_t size, skgpu::graphite::RenderPassDesc* pass) {
        auto key = this->pipelineKey(bytes, size, pass);
        if (!key.isValid()) return nullptr;
        auto* shared = context->priv().sharedContext();
        auto pipeline = shared->globalCache()->findGraphicsPipeline(
                key, skgpu::graphite::PipelineCreationFlags::kForPrecompilation);
        if (!pipeline || pipeline->isAsyncCompilationPending() ||
            !static_cast<skgpu::graphite::DawnGraphicsPipeline*>(pipeline.get())
                     ->dawnRenderPipeline()) {
            return nullptr;
        }
        return pipeline;
    }

    // a zero-count draw reaches WebKit's lazy Metal pipeline state creation
    // without rasterizing. the records select the exact cached Dawn pipelines
    // created by precompilePipelines, never a shader descriptor rebuilt in JS.
    int warmPipelines(uintptr_t dataPtr, size_t length) {
        if (destroyed || !context || length < sizeof(uint32_t)) {
            return -1;
        }
        struct WarmRecord {
            sk_sp<skgpu::graphite::GraphicsPipeline> pipeline;
            skgpu::graphite::RenderPassDesc pass;
        };
        std::vector<WarmRecord> records;
        const uint8_t* cursor = reinterpret_cast<const uint8_t*>(dataPtr);
        const uint8_t* end = cursor + length;
        uint32_t count = 0;
        memcpy(&count, cursor, sizeof(count));
        cursor += sizeof(count);
        for (uint32_t index = 0; index < count; ++index) {
            if (static_cast<size_t>(end - cursor) < sizeof(uint32_t)) {
                return -1;
            }
            uint32_t size = 0;
            memcpy(&size, cursor, sizeof(size));
            cursor += sizeof(size);
            if (!size || static_cast<size_t>(end - cursor) < size) {
                return -1;
            }
            skgpu::graphite::RenderPassDesc passDesc;
            auto pipeline = this->readyPipeline(cursor, size, &passDesc);
            if (!pipeline) return -1;
            cursor += size;
            records.push_back({std::move(pipeline), passDesc});
        }
        if (cursor != end) {
            return -1;
        }
        if (records.empty()) {
            return 0;
        }

        constexpr uint64_t kDummyBufferBytes = 65536;
        if (!warmBuffer) {
            wgpu::BufferDescriptor bufferDesc;
            bufferDesc.size = kDummyBufferBytes;
            bufferDesc.usage = wgpu::BufferUsage::Uniform | wgpu::BufferUsage::Storage |
                               wgpu::BufferUsage::Vertex;
            warmBuffer = device.CreateBuffer(&bufferDesc);
        }
        if (!warmSampledView) {
            wgpu::TextureDescriptor sampledTextureDesc;
            sampledTextureDesc.size = {1, 1, 1};
            sampledTextureDesc.format = wgpu::TextureFormat::RGBA8Unorm;
            sampledTextureDesc.usage = wgpu::TextureUsage::TextureBinding;
            warmSampledTexture = device.CreateTexture(&sampledTextureDesc);
            if (warmSampledTexture) {
                warmSampledView = warmSampledTexture.CreateView();
            }
            wgpu::SamplerDescriptor samplerDesc;
            warmSampler = device.CreateSampler(&samplerDesc);
        }
        if (!warmBuffer || !warmSampledView || !warmSampler) {
            return -1;
        }

        wgpu::CommandEncoder encoder = device.CreateCommandEncoder();
        auto warmAttachmentView = [&](wgpu::TextureFormat format,
                                      uint32_t sampleCount) -> wgpu::TextureView {
            for (const auto& entry : warmAttachments) {
                if (entry.format == format && entry.sampleCount == sampleCount) {
                    return entry.view;
                }
            }
            wgpu::TextureDescriptor desc;
            desc.size = {1, 1, 1};
            desc.format = format;
            desc.sampleCount = sampleCount;
            desc.usage = wgpu::TextureUsage::RenderAttachment;
            wgpu::Texture texture = device.CreateTexture(&desc);
            wgpu::TextureView view = texture ? texture.CreateView() : nullptr;
            if (!view) {
                return nullptr;
            }
            warmAttachments.push_back({format, sampleCount, std::move(texture), view});
            return view;
        };
        std::vector<bool> warmed(records.size(), false);
        for (size_t index = 0; index < records.size(); ++index) {
            if (warmed[index]) {
                continue;
            }
            const auto& desc = records[index].pass;
            const wgpu::TextureFormat colorFormat =
                    skgpu::graphite::TextureFormatToDawnFormat(desc.fColorAttachment.fFormat);
            const wgpu::TextureFormat depthFormat =
                    skgpu::graphite::TextureFormatToDawnFormat(
                            desc.fDepthStencilAttachment.fFormat);
            const uint32_t samples = static_cast<uint32_t>(desc.fSampleCount);
            if (colorFormat == wgpu::TextureFormat::Undefined || !samples) {
                return -1;
            }
            wgpu::TextureView colorView = warmAttachmentView(colorFormat, samples);
            wgpu::TextureView resolveView;
            const bool hasResolve = desc.fColorResolveAttachment.fFormat !=
                                    skgpu::graphite::TextureFormat::kUnsupported;
            if (hasResolve) {
                resolveView = warmAttachmentView(
                        skgpu::graphite::TextureFormatToDawnFormat(
                                desc.fColorResolveAttachment.fFormat),
                        1);
            }
            wgpu::RenderPassColorAttachment colorAttachment;
            colorAttachment.view = colorView;
            colorAttachment.resolveTarget = resolveView;
            colorAttachment.loadOp = wgpu::LoadOp::Clear;
            colorAttachment.storeOp = wgpu::StoreOp::Discard;
            wgpu::TextureView depthView;
            wgpu::RenderPassDepthStencilAttachment depthAttachment;
            const bool hasDepth = desc.fDepthStencilAttachment.fFormat !=
                                  skgpu::graphite::TextureFormat::kUnsupported;
            if (hasDepth) {
                depthView = warmAttachmentView(depthFormat, samples);
                depthAttachment.view = depthView;
                if (skgpu::graphite::TextureFormatHasDepth(
                            desc.fDepthStencilAttachment.fFormat)) {
                    depthAttachment.depthLoadOp = wgpu::LoadOp::Clear;
                    depthAttachment.depthStoreOp = wgpu::StoreOp::Discard;
                    depthAttachment.depthClearValue = 1.0f;
                }
                if (skgpu::graphite::TextureFormatHasStencil(
                            desc.fDepthStencilAttachment.fFormat)) {
                    depthAttachment.stencilLoadOp = wgpu::LoadOp::Clear;
                    depthAttachment.stencilStoreOp = wgpu::StoreOp::Discard;
                    depthAttachment.stencilClearValue = 0;
                }
            }
            if (!colorView || (hasResolve && !resolveView) || (hasDepth && !depthView)) {
                return -1;
            }
            wgpu::RenderPassDescriptor renderPassDesc;
            renderPassDesc.colorAttachmentCount = 1;
            renderPassDesc.colorAttachments = &colorAttachment;
            renderPassDesc.depthStencilAttachment = depthView ? &depthAttachment : nullptr;
            wgpu::RenderPassEncoder pass = encoder.BeginRenderPass(&renderPassDesc);
            for (size_t candidate = index; candidate < records.size(); ++candidate) {
                if (warmed[candidate]) {
                    continue;
                }
                const auto& next = records[candidate].pass;
                if (next.fColorAttachment.fFormat != desc.fColorAttachment.fFormat ||
                    next.fColorResolveAttachment.fFormat !=
                            desc.fColorResolveAttachment.fFormat ||
                    next.fDepthStencilAttachment.fFormat !=
                            desc.fDepthStencilAttachment.fFormat ||
                    next.fSampleCount != desc.fSampleCount) {
                    continue;
                }
                auto* pipeline = static_cast<skgpu::graphite::DawnGraphicsPipeline*>(
                        records[candidate].pipeline.get());
                const auto& layouts = pipeline->dawnGroupLayouts();
                wgpu::BindGroupEntry uniforms[3];
                for (uint32_t binding = 0; binding < 3; ++binding) {
                    uniforms[binding].binding = binding;
                    uniforms[binding].buffer = warmBuffer;
                    uniforms[binding].size = kDummyBufferBytes;
                }
                wgpu::BindGroupDescriptor uniformGroupDesc;
                uniformGroupDesc.layout = layouts[0];
                uniformGroupDesc.entryCount = 3;
                uniformGroupDesc.entries = uniforms;
                wgpu::BindGroup uniformGroup = device.CreateBindGroup(&uniformGroupDesc);
                if (!uniformGroup) {
                    return -1;
                }
                pass.SetPipeline(pipeline->dawnRenderPipeline());
                const uint32_t dynamicOffsets[3] = {0, 0, 0};
                pass.SetBindGroup(0, uniformGroup, 3, dynamicOffsets);
                if (pipeline->textureSamplerCount()) {
                    std::vector<wgpu::BindGroupEntry> textures(
                            pipeline->textureSamplerCount() * 2);
                    for (uint32_t pair = 0; pair < pipeline->textureSamplerCount(); ++pair) {
                        textures[pair * 2].binding = pair * 2;
                        textures[pair * 2].sampler = warmSampler;
                        textures[pair * 2 + 1].binding = pair * 2 + 1;
                        textures[pair * 2 + 1].textureView = warmSampledView;
                    }
                    wgpu::BindGroupDescriptor textureGroupDesc;
                    textureGroupDesc.layout = layouts[1];
                    textureGroupDesc.entryCount = textures.size();
                    textureGroupDesc.entries = textures.data();
                    wgpu::BindGroup textureGroup = device.CreateBindGroup(&textureGroupDesc);
                    if (!textureGroup) {
                        return -1;
                    }
                    pass.SetBindGroup(1, textureGroup);
                }
                pass.SetVertexBuffer(0, warmBuffer);
                pass.SetVertexBuffer(1, warmBuffer);
                pass.Draw(0);
                warmed[candidate] = true;
            }
            pass.End();
        }
        wgpu::CommandBuffer commands = encoder.Finish();
        if (!commands) {
            return -1;
        }
        queue.Submit(1, &commands);
        return static_cast<int>(records.size());
    }

    bool checkAsyncWorkCompletion() {
        if (destroyed || !context) {
            return true;
        }
        context->checkAsyncWorkCompletion();
        return counters.asyncPipelineCompilesPending == 0 &&
               !context->hasUnfinishedGpuWork();
    }

    bool hasPendingPipelineCompiles() const {
        return counters.asyncPipelineCompilesPending > 0;
    }

    GraphiteOutstandingSubmissionPoll pollOutstandingSubmissionDepth() {
        GraphiteOutstandingSubmissionPoll poll;
        poll.deviceLost = this->isDeviceLost();
        if (poll.deviceLost || destroyed || !context) {
            return poll;
        }
        context->checkAsyncWorkCompletion();
        poll.outstandingDepth = static_cast<double>(context->outstandingSubmissionCount());
        poll.submissionsCompleted = static_cast<double>(counters.submissionsCompleted);
        poll.submissionsRetired = static_cast<double>(counters.submissionsRetired);
        poll.deviceLost = this->isDeviceLost();
        return poll;
    }

    // a profile measurement is the only time the per-submission cpu timers run: outside one,
    // submitRecording and the Dawn queue read no clock and the *CpuMicros counters hold still.
    void beginProfileMeasurement() {
        profileMaxima = {};
        this->setProfileMeasurementActive(true);
    }

    GraphiteProfileMaxima finishProfileMeasurement() {
        this->setProfileMeasurementActive(false);
        return profileMaxima;
    }

    void setProfileMeasurementActive(bool active) {
        profileMeasurementActive = active;
        if (destroyed || !context) {
            return;
        }
        static_cast<const skgpu::graphite::DawnSharedContext*>(context->priv().sharedContext())
                ->setCpuTimingEnabled(active);
    }

    sk_sp<SkSurface> createTextureSurface(const wgpu::Texture& texture, int width, int height) {
        if (destroyed || !recorder || !context || width <= 0 || height <= 0) {
            return nullptr;
        }
        if (!texture) {
            return nullptr;
        }

        const skgpu::graphite::BackendTexture backendTexture =
                skgpu::graphite::BackendTextures::MakeDawn(texture.Get());
        return SkSurfaces::WrapBackendTexture(recorder.get(),
                                              backendTexture,
                                              SkColorSpace::MakeSRGB(),
                                              peach_canvaskit::textSurfaceProps(),
                                              nullptr,
                                              nullptr,
                                              "SootSimGraphiteTextureSurface");
    }

    sk_sp<SkImage> makeImageFromTexture(WGPUTexture texture,
                                        int textureFormat,
                                        int width,
                                        int height,
                                        bool opaque,
                                        void (*releaseProc)(void*),
                                        void* releaseCtx,
                                        bool displayP3 = false) {
        auto fail = [=]() -> sk_sp<SkImage> {
            if (releaseProc) releaseProc(releaseCtx);
            return nullptr;
        };
        if (destroyed || !recorder || !context || !texture || width <= 0 || height <= 0) {
            return fail();
        }

        SkColorType colorType;
        switch (static_cast<wgpu::TextureFormat>(textureFormat)) {
            case wgpu::TextureFormat::RGBA8Unorm:
            case wgpu::TextureFormat::RGBA8UnormSrgb:
                colorType = opaque ? kRGB_888x_SkColorType : kRGBA_8888_SkColorType;
                break;
            case wgpu::TextureFormat::BGRA8Unorm:
            case wgpu::TextureFormat::BGRA8UnormSrgb:
                colorType = opaque ? kRGB_888x_SkColorType : kBGRA_8888_SkColorType;
                break;
            case wgpu::TextureFormat::R8Unorm:
                colorType = kAlpha_8_SkColorType;
                break;
            default:
                return fail();
        }

        // WrapTexture runs the release itself when it fails
        const skgpu::graphite::BackendTexture backendTexture =
                skgpu::graphite::BackendTextures::MakeDawn(texture);
        auto colorSpace = colorType == kAlpha_8_SkColorType ? nullptr
            : displayP3 ? SkColorSpace::MakeRGB(SkNamedTransferFn::kSRGB, SkNamedGamut::kDisplayP3)
                        : SkColorSpace::MakeSRGB();
        return SkImages::WrapTexture(recorder.get(),
                                     backendTexture,
                                     colorType,
                                     opaque ? kOpaque_SkAlphaType : kPremul_SkAlphaType,
                                     std::move(colorSpace),
                                     skgpu::Origin::kTopLeft,
                                     releaseProc,
                                     releaseCtx,
                                     "SootSimGraphiteTextureImage");
    }

    // an 8-bit biplanar 4:2:0 texture through its two plane views (r8unorm
    // plane0-only, rg8unorm plane1-only): graphite samples the planes
    // themselves and converts with the caller's matrix and range. the caller
    // states the source's chroma siting on each axis; graphite samples only
    // centered siting and refuses any other. releaseId follows
    // makeImageFromTexture.
    sk_sp<SkImage> makeImageFromYUVATextureViews(const wgpu::TextureView& y,
                                                 const wgpu::TextureView& uv,
                                                 int width,
                                                 int height,
                                                 SkYUVColorSpace yuvColorSpace,
                                                 SkYUVAInfo::Siting sitingX,
                                                 SkYUVAInfo::Siting sitingY,
                                                 sk_sp<SkColorSpace> colorSpace,
                                                 int releaseId) {
        bool eightBit = false;
        switch (yuvColorSpace) {
            case kJPEG_Full_SkYUVColorSpace:
            case kRec601_Limited_SkYUVColorSpace:
            case kRec709_Full_SkYUVColorSpace:
            case kRec709_Limited_SkYUVColorSpace:
            case kBT2020_8bit_Full_SkYUVColorSpace:
            case kBT2020_8bit_Limited_SkYUVColorSpace:
                eightBit = true;
                break;
            default:
                break;
        }
        const bool centered = sitingX == SkYUVAInfo::Siting::kCentered &&
                              sitingY == SkYUVAInfo::Siting::kCentered;
        if (destroyed || !recorder || !context || width <= 0 || height <= 0 || !y || !uv ||
            !eightBit || !centered) {
            if (releaseId != 0) {
                graphiteTextureImageReleased(releaseId);
            }
            return nullptr;
        }

        const SkYUVAInfo yuvaInfo({width, height},
                                  SkYUVAInfo::PlaneConfig::kY_UV,
                                  SkYUVAInfo::Subsampling::k420,
                                  yuvColorSpace,
                                  kTopLeft_SkEncodedOrigin,
                                  sitingX,
                                  sitingY);
        SkISize planeSizes[SkYUVAInfo::kMaxPlanes];
        yuvaInfo.planeDimensions(planeSizes);
        const auto plane = [](wgpu::TextureFormat format) {
            return skgpu::graphite::DawnTextureInfo(skgpu::graphite::SampleCount::k1,
                                                    skgpu::Mipmapped::kNo,
                                                    format,
                                                    wgpu::TextureUsage::TextureBinding,
                                                    wgpu::TextureAspect::All);
        };
        const skgpu::graphite::BackendTexture planes[] = {
                skgpu::graphite::BackendTextures::MakeDawn(
                        planeSizes[0], plane(wgpu::TextureFormat::R8Unorm), y.Get()),
                skgpu::graphite::BackendTextures::MakeDawn(
                        planeSizes[1], plane(wgpu::TextureFormat::RG8Unorm), uv.Get()),
        };
        // TextureFromYUVATextures runs the release itself when it fails
        return SkImages::TextureFromYUVATextures(
                recorder.get(),
                skgpu::graphite::YUVABackendTextures(yuvaInfo, planes),
                std::move(colorSpace),
                releaseId != 0 ? releaseGraphiteTextureImage : nullptr,
                reinterpret_cast<void*>(static_cast<intptr_t>(releaseId)),
                "SootSimGraphiteYUVATextureImage");
    }

    void setWholeMaskResampling(bool enabled) {
        skgpu::graphite::SetWholeMaskResampling(enabled);
    }

    GraphiteRecordingSubmission submitRecording(GraphitePresentBatch* present = nullptr) {
        peach_measure::Scope measure(peach_measure::kSubmit);
        GraphiteRecordingSubmission result;
        if (destroyed || !context || !recorder || counters.deviceLost || context->isDeviceLost()) {
            ++counters.submitFailures;
            counters.deviceLost = true;
            return result;
        }

        const bool timed = profileMeasurementActive;
        const auto elapsedMicros = [](std::chrono::steady_clock::time_point start) {
            return static_cast<uint64_t>(std::chrono::duration_cast<std::chrono::microseconds>(
                                                 std::chrono::steady_clock::now() - start)
                                                 .count());
        };
        const auto snapStart =
                timed ? std::chrono::steady_clock::now() : std::chrono::steady_clock::time_point();
        std::unique_ptr<skgpu::graphite::Recording> recording;
        {
            peach_measure::Scope snap(peach_measure::kRecord);
            recording = recorder->snap();
        }
        skgpu::graphite::ClearUncompiledPipelineMarks();
        if (timed) {
            counters.recorderSnapCpuMicros += elapsedMicros(snapStart);
        }
        result.approximateMaskDraws =
                static_cast<int>(skgpu::graphite::TakeApproximateWholeMaskDraws());
        ++counters.recordingSnapshots;
        if (!recording) {
            if (present) present->encode();
            result.submitted = true;
            return result;
        }

        const auto insertionStart =
                timed ? std::chrono::steady_clock::now() : std::chrono::steady_clock::time_point();
        const skgpu::graphite::InsertStatus inserted = context->insertRecording({recording.get()});
        if (timed) {
            counters.recordingInsertionCpuMicros += elapsedMicros(insertionStart);
        }
        ++counters.recordingInsertions;
        if (!inserted) {
            ++counters.submitFailures;
            return result;
        }
        result.insertedRecordings = 1;

        skgpu::graphite::DawnQueueManager* dawnQueue = nullptr;
        if (present) {
            // webkit can clear a copy source at encode time until a render pass initializes it.
            present->encode();
            dawnQueue = static_cast<skgpu::graphite::DawnQueueManager*>(
                    context->priv().queueManager());
            dawnQueue->setPendingPostSubmit(std::move(present->commands));
        }

        ++counters.recordingSubmissions;
        recordingInFlight = true;
        const bool submitted = context->submit(skgpu::graphite::SubmitInfo(
                skgpu::graphite::SyncToCpu::kNo));
        recordingInFlight = false;
        if (dawnQueue) present->commands = dawnQueue->takePendingPostSubmit();
        if (!submitted) {
            ++counters.submitFailures;
        }
        if (context->isDeviceLost()) {
            counters.deviceLost = true;
        }
        result.submitted = submitted;
        return result;
    }

    void setMaxBudgetedBytes(size_t bytes) {
        lastTotalBudgetBytes = bytes;
        if (!destroyed && context && recorder) {
            context->setMaxBudgetedBytes(effectiveContextBudgetFor(bytes, constrainedMemory));
            recorder->setMaxBudgetedBytes(effectiveRecorderBudgetFor(bytes, constrainedMemory));
            if (imageProvider) {
                imageProvider->setMaxBytes(
                        effectiveImageProviderBudgetFor(bytes, constrainedMemory));
            }
        }
    }

    void clearImageCache() {
        if (imageProvider) {
            imageProvider->clear();
        }
    }

    void recordDeferredCleanupResult(size_t before) {
        const size_t after = context->currentBudgetedBytes() + recorder->currentBudgetedBytes();
        if (before > after) {
            counters.cleanupFreedBytes += before - after;
        }
    }

    void performDeferredCleanup(int msNotUsed) {
        if (destroyed || !context || !recorder) {
            return;
        }
        ++counters.cleanupRequests;
        const size_t before = context->currentBudgetedBytes() + recorder->currentBudgetedBytes();
        const auto age = std::chrono::milliseconds(msNotUsed);
        if (constrainedMemory && imageProvider && msNotUsed > 0) imageProvider->purgeUnused(age);
        context->performDeferredCleanup(age);
        // perf: two idle phone-sized targets can overlap the next screen. age them
        // out in one sweep while keeping the full budget for hot textures.
        const bool pressure = constrainedMemory && recorder->currentPurgeableBytes() >= 24 * (1 << 20);
        recorder->performDeferredCleanup(pressure ? std::min(age, std::chrono::milliseconds(180)) : age);
        this->recordDeferredCleanupResult(before);
    }

    void freeGpuResources() {
        if (destroyed || !context || !recorder) {
            return;
        }
        ++counters.freeGpuResourcesCalls;
        this->clearImageCache();
        recorder->freeGpuResources();
        context->freeGpuResources();
    }

    void markDeviceLost() { counters.deviceLost = true; }

    // replay subphase timers run per draw batch, so a measurement run turns them on explicitly
    // and everything else pays one bool load per site.
    void setReplayInstrumentationEnabled(bool enabled) {
        if (destroyed || !context) {
            return;
        }
        static_cast<const skgpu::graphite::DawnSharedContext*>(context->priv().sharedContext())
                ->setReplayInstrumentationEnabled(enabled);
        counters.replayInstrumentationEnabled = enabled;
    }

    // What the non-purgeable working set is made of, and who is holding it. Walks both caches, so
    // it is a measurement call; nothing on a frame path may use it.
    const std::string& residencyReportJson() {
        serializedResidency.clear();
        if (destroyed || !context || !recorder) {
            serializedResidency = "{}";
            return serializedResidency;
        }
        serializedResidency.append("{\"context\":");
        appendResidencyPoolJson(serializedResidency,
                                context->priv().resourceProvider()->nonpurgeableReport());
        serializedResidency.append(",\"recorder\":");
        appendResidencyPoolJson(serializedResidency,
                                recorder->priv().resourceProvider()->nonpurgeableReport());
        serializedResidency.push_back('}');
        return serializedResidency;
    }

    bool isDeviceLost() const {
        return counters.deviceLost || destroyed || (context && context->isDeviceLost());
    }

    GraphiteStats getStats() const {
        GraphiteStats stats;
        stats.deviceIdentityChecks = static_cast<double>(counters.deviceIdentityChecks);
        stats.queueIdentityChecks = static_cast<double>(counters.queueIdentityChecks);
        stats.sameDeviceVerified = counters.sameDeviceVerified;
        stats.sameQueueVerified = counters.sameQueueVerified;
        stats.recordingSnapshots = static_cast<double>(counters.recordingSnapshots);
        stats.recorderSnapCpuMicros = static_cast<double>(counters.recorderSnapCpuMicros);
        stats.recordingInsertions = static_cast<double>(counters.recordingInsertions);
        stats.recordingInsertionCpuMicros =
                static_cast<double>(counters.recordingInsertionCpuMicros);
        stats.recordingSubmissions = static_cast<double>(counters.recordingSubmissions);
        stats.commandBufferFinishes = static_cast<double>(counters.commandBufferFinishes);
        stats.commandBufferFinishCpuMicros =
                static_cast<double>(counters.commandBufferFinishCpuMicros);
        stats.queueSubmissions = static_cast<double>(counters.queueSubmissions);
        stats.queueSubmissionCpuMicros = static_cast<double>(counters.queueSubmissionCpuMicros);
        stats.encodedRenderPasses = static_cast<double>(counters.encodedRenderPasses);
        stats.encodedRenderPassCommands =
                static_cast<double>(counters.encodedRenderPassCommands);
        stats.encodedDrawCommands = static_cast<double>(counters.encodedDrawCommands);
        stats.submitFailures = static_cast<double>(counters.submitFailures);
        stats.cleanupRequests = static_cast<double>(counters.cleanupRequests);
        stats.cleanupFreedBytes = static_cast<double>(counters.cleanupFreedBytes);
        stats.freeGpuResourcesCalls = static_cast<double>(counters.freeGpuResourcesCalls);
        stats.imageCacheHits = static_cast<double>(counters.imageCacheHits);
        stats.imageCacheMisses = static_cast<double>(counters.imageCacheMisses);
        stats.imageCacheUploads = static_cast<double>(counters.imageCacheUploads);
        stats.imageCacheEvictions = static_cast<double>(counters.imageCacheEvictions);
        stats.imageCacheBytes = static_cast<double>(counters.imageCacheBytes);
        stats.imageCacheEntries = static_cast<double>(counters.imageCacheEntries);
        stats.shaderModuleCreations = static_cast<double>(counters.shaderModuleCreations);
        stats.renderPipelineCreations = static_cast<double>(counters.renderPipelineCreations);
        stats.shaderModuleCreationCpuMicros =
                static_cast<double>(counters.shaderModuleCreationCpuMicros);
        stats.renderPipelineCreationCpuMicros =
                static_cast<double>(counters.renderPipelineCreationCpuMicros);
        stats.pipelineCacheHits = static_cast<double>(counters.pipelineCacheHits);
        stats.pipelineCacheMisses = static_cast<double>(counters.pipelineCacheMisses);
        stats.precompiledPipelineHits = static_cast<double>(counters.precompiledPipelineHits);
        stats.capturedPipelines = static_cast<double>(capturedPipelines.size());
        stats.unserializablePipelines = static_cast<double>(counters.unserializablePipelines);
        stats.precompiledPipelinesLoaded =
                static_cast<double>(counters.precompiledPipelinesLoaded);
        stats.precompiledPipelinesRejected =
                static_cast<double>(counters.precompiledPipelinesRejected);
        stats.asyncPipelineCompilesStarted =
                static_cast<double>(counters.asyncPipelineCompilesStarted);
        stats.asyncPipelineCompilesFinished =
                static_cast<double>(counters.asyncPipelineCompilesFinished);
        stats.asyncPipelineCompilesFailed =
                static_cast<double>(counters.asyncPipelineCompilesFailed);
        stats.asyncPipelineCompilesPending =
                static_cast<double>(counters.asyncPipelineCompilesPending);
        stats.pendingPipelineFallbacks =
                static_cast<double>(counters.pendingPipelineFallbacks);
        stats.pipelineCreationCpuMicros = static_cast<double>(counters.pipelineCreationCpuMicros);
        stats.submissionsCompleted = static_cast<double>(counters.submissionsCompleted);
        stats.submissionGpuLatencyMicros = static_cast<double>(counters.submissionGpuLatencyMicros);
        stats.submissionGpuLatencyMaxMicros = static_cast<double>(counters.submissionGpuLatencyMaxMicros);
        stats.submissionsRetired = static_cast<double>(counters.submissionsRetired);
        stats.submissionRetireLagMicros = static_cast<double>(counters.submissionRetireLagMicros);
        stats.submissionRetireLagMaxMicros = static_cast<double>(counters.submissionRetireLagMaxMicros);
        stats.submissionGpuLatencyUnder1Ms = static_cast<double>(counters.submissionGpuLatencyUnder1Ms);
        stats.submissionGpuLatencyUnder2Ms = static_cast<double>(counters.submissionGpuLatencyUnder2Ms);
        stats.submissionGpuLatencyUnder4Ms = static_cast<double>(counters.submissionGpuLatencyUnder4Ms);
        stats.submissionGpuLatencyUnder8Ms = static_cast<double>(counters.submissionGpuLatencyUnder8Ms);
        stats.submissionGpuLatencyUnder17Ms = static_cast<double>(counters.submissionGpuLatencyUnder17Ms);
        stats.submissionGpuLatencyUnder33Ms = static_cast<double>(counters.submissionGpuLatencyUnder33Ms);
        stats.submissionGpuLatencyOver33Ms = static_cast<double>(counters.submissionGpuLatencyOver33Ms);
        stats.submissionDepthSamples = static_cast<double>(counters.submissionDepthSamples);
        stats.submissionDepthSum = static_cast<double>(counters.submissionDepthSum);
        stats.submissionDepthMax = static_cast<double>(counters.submissionDepthMax);
        stats.submissionDepth0 = static_cast<double>(counters.submissionDepth0);
        stats.submissionDepth1 = static_cast<double>(counters.submissionDepth1);
        stats.submissionDepth2 = static_cast<double>(counters.submissionDepth2);
        stats.submissionDepth3 = static_cast<double>(counters.submissionDepth3);
        stats.submissionDepth4 = static_cast<double>(counters.submissionDepth4);
        stats.submissionDepth5 = static_cast<double>(counters.submissionDepth5);
        stats.submissionDepth6Plus = static_cast<double>(counters.submissionDepth6Plus);
        stats.insertCommandBufferSetupCpuMicros = static_cast<double>(counters.insertCommandBufferSetupCpuMicros);
        stats.insertDeferredTargetSetupCpuMicros = static_cast<double>(counters.insertDeferredTargetSetupCpuMicros);
        stats.insertLazyProxyInstantiationCpuMicros = static_cast<double>(counters.insertLazyProxyInstantiationCpuMicros);
        stats.insertAddCommandsCpuMicros = static_cast<double>(counters.insertAddCommandsCpuMicros);
        stats.replayBeginRenderPassCalls = static_cast<double>(counters.replayBeginRenderPassCalls);
        stats.replayBeginRenderPassCpuMicros = static_cast<double>(counters.replayBeginRenderPassCpuMicros);
        stats.replayPipelineLookupCalls = static_cast<double>(counters.replayPipelineLookupCalls);
        stats.replayPipelineLookupCpuMicros = static_cast<double>(counters.replayPipelineLookupCpuMicros);
        stats.replayTextureBindGroupCalls = static_cast<double>(counters.replayTextureBindGroupCalls);
        stats.replayTextureBindGroupCpuMicros = static_cast<double>(counters.replayTextureBindGroupCpuMicros);
        stats.replayUniformBindGroupCalls = static_cast<double>(counters.replayUniformBindGroupCalls);
        stats.replayUniformBindGroupCpuMicros = static_cast<double>(counters.replayUniformBindGroupCpuMicros);
        stats.replayDynamicBufferWriteCalls = static_cast<double>(counters.replayDynamicBufferWriteCalls);
        stats.replayDynamicBufferWriteCpuMicros = static_cast<double>(counters.replayDynamicBufferWriteCpuMicros);
        stats.replayInstrumentationEnabled = counters.replayInstrumentationEnabled;
        stats.deviceLost = this->isDeviceLost();
        if (context && recorder) {
            stats.contextCurrentBudgetedBytes =
                    static_cast<double>(context->currentBudgetedBytes());
            stats.contextCurrentPurgeableBytes =
                    static_cast<double>(context->currentPurgeableBytes());
            stats.recorderCurrentBudgetedBytes =
                    static_cast<double>(recorder->currentBudgetedBytes());
            stats.recorderCurrentPurgeableBytes =
                    static_cast<double>(recorder->currentPurgeableBytes());
            stats.currentBudgetedBytes = stats.contextCurrentBudgetedBytes +
                                         stats.recorderCurrentBudgetedBytes;
            stats.currentPurgeableBytes = static_cast<double>(context->currentPurgeableBytes() +
                                                              recorder->currentPurgeableBytes());
            stats.maxBudgetedBytes = static_cast<double>(context->maxBudgetedBytes() +
                                                         recorder->maxBudgetedBytes());
            stats.contextMaxBudgetedBytes = static_cast<double>(context->maxBudgetedBytes());
            stats.recorderMaxBudgetedBytes = static_cast<double>(recorder->maxBudgetedBytes());
            stats.imageCacheMaxBytes = imageProvider
                                               ? static_cast<double>(imageProvider->maxBytes())
                                               : 0;
        }
        return stats;
    }
};

// the native frame's submit: bit 0 whether the recording submitted, bit 1
// whether it resampled a whole-shape mask; -1 without a device
extern "C" int peach_frame_graphite_submit() {
    if (!gFrameDevice) {
        return -1;
    }
    const GraphiteRecordingSubmission submission = gFrameDevice->submitRecording();
    return (submission.submitted ? 1 : 0) | (submission.approximateMaskDraws > 0 ? 2 : 0);
}

extern "C" void peach_frame_graphite_release_raster(uint32_t id) {
    if (gFrameDevice && gFrameDevice->imageProvider) gFrameDevice->imageProvider->releaseRaster(id);
}

// uploads a cpu image before the frame that first draws it. 1 when it was not on the gpu yet
extern "C" int peach_frame_graphite_prepare_image(const SkImage* image, bool mipmapped) {
    if (!gFrameDevice || gFrameDevice->isDeviceLost() || !image || image->isTextureBacked()) return 0;
    const uint64_t uploads = gFrameDevice->counters.imageCacheUploads;
    gFrameDevice->imageProvider->findOrCreate(gFrameDevice->recorder.get(), image, {mipmapped});
    return gFrameDevice->counters.imageCacheUploads != uploads;
}

// the queue's outstanding submissions after processing finished ones; -1 lost
extern "C" int peach_frame_graphite_outstanding() {
    if (!gFrameDevice) {
        return -1;
    }
    const GraphiteOutstandingSubmissionPoll poll = gFrameDevice->pollOutstandingSubmissionDepth();
    return poll.deviceLost ? -1 : static_cast<int>(poll.outstandingDepth);
}

extern "C" WGPUQueue peach_frame_graphite_queue() {
    return gFrameDevice ? gFrameDevice->queue.Get() : nullptr;
}

extern "C" EMSCRIPTEN_KEEPALIVE void peach_frame_graphite_set_backing(
        int index, WGPUTexture texture, int width, int height) {
    const wgpu::Texture acquired = wgpu::Texture::Acquire(texture);
    if (!gFrameDevice || index < 0 || index >= GraphiteDeviceContext::kMaxFrameBackings) {
        return;
    }
    auto& slot = gFrameDevice->frameBackings[index];
    slot.reset();
    slot.texture = acquired;
    slot.width = width > 0 ? static_cast<uint32_t>(width) : 0u;
    slot.height = height > 0 ? static_cast<uint32_t>(height) : 0u;
}

// binds a backend display to present slot `index` for the frame: the slot
// takes a reference to the texture and borrows the canvas context
extern "C" void peach_frame_graphite_bind_display(
        int index, SkSurface* surface, WGPUTexture texture, int width, int height,
        void* canvasContext, int browserTree, int surfaceRole) {
    if (!gFrameDevice || index < 0 || index >= GraphiteDeviceContext::kMaxFrameBackings) {
        return;
    }
    auto& slot = gFrameDevice->frameBackings[index];
    slot.reset();
    if (texture) wgpuTextureAddRef(texture);
    slot.texture = wgpu::Texture::Acquire(texture);
    slot.target = surface ? static_cast<skgpu::graphite::Surface*>(surface)->target().proxy() : nullptr;
    slot.width = width > 0 ? static_cast<uint32_t>(width) : 0u;
    slot.height = height > 0 ? static_cast<uint32_t>(height) : 0u;
    slot.canvasContext = canvasContext;
    slot.borrowedContext = true;
    slot.browserTree = browserTree;
    slot.surfaceRole = surfaceRole;
}

extern "C" void peach_frame_graphite_clear_backings() {
    if (!gFrameDevice) {
        return;
    }
    for (auto& backing : gFrameDevice->frameBackings) {
        backing.reset();
    }
}

namespace {

int encodePresentBatch(int mask, int visibleMask, double epochMs,
                       wgpu::CommandBuffer& outCmd, int& outCopied) {
    outCmd = nullptr;
    outCopied = 0;
    if (!gFrameDevice || gFrameDevice->isDeviceLost()) {
        return -1;
    }
    gFrameDevice->forgetPresentedCanvases();
    constexpr int kMax = GraphiteDeviceContext::kMaxFrameBackings;
    uint32_t treeFlagsArr[kMax] = {};
    bool paintedArr[kMax] = {};
    bool composesArr[kMax] = {};
    bool wantsPageArr[kMax] = {};
    int homeIdx = -1, app1Idx = -1, app2Idx = -1, overlayIdx = -1;
    int dirtyUnifiedCount = 0;
    int heldMask = 0;
    for (int index = 0; index < kMax; ++index) {
        const auto& backing = gFrameDevice->frameBackings[index];
        if (!backing.texture || backing.width == 0 || backing.height == 0) {
            continue;
        }
        const int bit = 1 << index;
        // a page left out of this recording keeps its picture, and the layers staged with that
        // page wait for the frame that draws it. the frame still counts it as handled.
        const bool held = (mask & bit) != 0 &&
                          skgpu::graphite::SkippedForUncompiledPipelines(backing.target);
        if (held) heldMask |= bit;
        const bool painted = (mask & bit) != 0 && !held;
        paintedArr[index] = painted;
        if (painted && backing.browserTree) {
            if (!peach_browser_tree_present_borrowed(
                        backing.browserTree, backing.width, backing.height, backing.texture.Get())) {
                return -2;
            }
        }
        const uint32_t treeFlags =
                backing.browserTree
                        ? peach_browser_tree_flags(backing.browserTree, backing.width, backing.height)
                        : 0u;
        treeFlagsArr[index] = treeFlags;
        composesArr[index] = (treeFlags & 2u) != 0;
        const bool onPage = ((visibleMask & bit) != 0) && backing.canvasContext != nullptr;
        wantsPageArr[index] = (painted || composesArr[index]) && onPage;
        if (onPage) {
            if (backing.surfaceRole == 1) homeIdx = index;
            else if (backing.surfaceRole == 2) app1Idx = index;
            else if (backing.surfaceRole == 3) app2Idx = index;
            else if (backing.surfaceRole == 4) overlayIdx = index;
        }
        if (wantsPageArr[index] &&
            (backing.surfaceRole == 1 || backing.surfaceRole == 2 || backing.surfaceRole == 4)) {
            ++dirtyUnifiedCount;
        }
    }

    auto sameDimsAndTree = [&](int a, int b) {
        if (a < 0 || b < 0) return false;
        const auto& ba = gFrameDevice->frameBackings[a];
        const auto& bb = gFrameDevice->frameBackings[b];
        return ba.browserTree && bb.browserTree && ba.width == bb.width && ba.height == bb.height;
    };
    constexpr uint32_t kHiddenSurface = 16u;
    const bool appTwoActive =
            app2Idx >= 0 && (wantsPageArr[app2Idx] || !(treeFlagsArr[app2Idx] & kHiddenSurface));
    const bool keepUnifiedOverlay =
            gFrameDevice->unifiedOnOverlay &&
            (dirtyUnifiedCount >= 2 ||
             (dirtyUnifiedCount == 1 && gFrameDevice->unifiedQuietFrames < 3));
    // a shared home backdrop must outlive the foreground app canvas.
    const bool sharedHome = app1Idx >= 0 && (treeFlagsArr[app1Idx] & 8u);
    const bool overlayCanUnify =
            !appTwoActive && overlayIdx >= 0 && gFrameDevice->frameBackings[overlayIdx].browserTree &&
            (homeIdx < 0 || sameDimsAndTree(overlayIdx, homeIdx)) &&
            (app1Idx < 0 || sameDimsAndTree(overlayIdx, app1Idx)) &&
            ((dirtyUnifiedCount >= 2 && (wantsPageArr[overlayIdx] || sharedHome)) ||
             keepUnifiedOverlay);
    const bool appCanUnify =
            !overlayCanUnify && !sharedHome && !appTwoActive && !gFrameDevice->unifiedOnOverlay &&
            homeIdx >= 0 && app1Idx >= 0 && wantsPageArr[homeIdx] && wantsPageArr[app1Idx] &&
            !(treeFlagsArr[app1Idx] & kHiddenSurface) &&
            !(overlayIdx >= 0 && wantsPageArr[overlayIdx]) && sameDimsAndTree(app1Idx, homeIdx);

    wgpu::CommandEncoder encoder;
    int copied = 0;
    int presentedMask = 0;
    auto finishAndReturn = [&]() -> int {
        if (encoder) {
            outCmd = encoder.Finish();
            if (!outCmd) return -1;
        }
        outCopied = copied;
        return presentedMask | heldMask;
    };

    if (overlayCanUnify || appCanUnify) {
        const int targetIdx = overlayCanUnify ? overlayIdx : app1Idx;
        const auto& targetBacking = gFrameDevice->frameBackings[targetIdx];
        encoder = gFrameDevice->device.CreateCommandEncoder();
        if (!encoder) return -1;
        WGPUTexture rawDst = peach_webgpu_canvas_texture(targetBacking.canvasContext);
        if (!rawDst) return -1;
        const wgpu::Texture dst = wgpu::Texture::Acquire(rawDst);
        int stack[3];
        int stackCount = 0;
        // perf: on tab switches the new app backing can start the stack itself.
        // skip the full-screen clear only when no layer can sample the home deck.
        constexpr uint32_t kClearOnly = 64u, kFlatFrame = 128u;
        const bool appStartsStack = homeIdx >= 0 && !wantsPageArr[homeIdx] &&
                (treeFlagsArr[homeIdx] & kClearOnly) && app1Idx >= 0 && paintedArr[app1Idx] &&
                (treeFlagsArr[app1Idx] & kFlatFrame);
        if (homeIdx >= 0 && !appStartsStack) stack[stackCount++] = homeIdx;
        if (app1Idx >= 0) stack[stackCount++] = app1Idx;
        if (overlayCanUnify) stack[stackCount++] = overlayIdx;
        bool hasBase = false;
        for (int s = 0; s < stackCount; ++s) {
            const int idx = stack[s];
            const auto& b = gFrameDevice->frameBackings[idx];
            const bool dirty = wantsPageArr[idx];
            const int drew = peach_browser_tree_compose_surface(
                    b.browserTree, encoder.Get(), dst.Get(), epochMs, hasBase ? 1 : 0,
                    dirty ? 0 : 1);
            if (drew < 0) return -2;
            if (drew > 0) hasBase = true;
            if (dirty) presentedMask |= (1 << idx);
        }
        gFrameDevice->unifiedOnOverlay = overlayCanUnify;
        gFrameDevice->unifiedQuietFrames =
                dirtyUnifiedCount >= 2 ? 0 : gFrameDevice->unifiedQuietFrames + 1;
        gFrameDevice->unifiedTargetTree = targetBacking.browserTree;
        gFrameDevice->unifiedCoveredTrees[0] =
                homeIdx >= 0 ? gFrameDevice->frameBackings[homeIdx].browserTree : 0;
        gFrameDevice->unifiedCoveredTrees[1] =
                overlayCanUnify && app1Idx >= 0 ? gFrameDevice->frameBackings[app1Idx].browserTree : 0;
        gFrameDevice->coveredTree = 0;
        copied = 1;
        // seed home before the browser can expose it by clearing the app canvas.
        if (appCanUnify && (peach_browser_tree_flags(targetBacking.browserTree,
                targetBacking.width, targetBacking.height) & kHiddenSurface)) {
            const auto& home = gFrameDevice->frameBackings[homeIdx];
            auto underlay = wgpu::Texture::Acquire(peach_webgpu_canvas_texture(home.canvasContext));
            if (!underlay) return -1;
            if (peach_browser_tree_compose_surface(home.browserTree, encoder.Get(), underlay.Get(),
                                                   epochMs, 0, 1) < 0) return -2;
            ++copied;
        }
        // mark any offscreen dirty surfaces as presented in their own backing
        for (int index = 0; index < kMax; ++index) {
            const int bit = 1 << index;
            if ((presentedMask & bit) != 0) continue;
            if ((paintedArr[index] || composesArr[index]) && (visibleMask & bit) == 0) {
                presentedMask |= bit;
            }
        }
        return finishAndReturn();
    }

    // the target also contains home's pixels until it presents its own tree again.
    const bool exitingUnified = gFrameDevice->unifiedTargetTree != 0;
    int covered = 0;
    for (int index = 0; index < kMax; ++index) {
        const auto& backing = gFrameDevice->frameBackings[index];
        if (!backing.texture || backing.width == 0 || backing.height == 0) {
            continue;
        }
        const int bit = 1 << index;
        const bool painted = paintedArr[index];
        const uint32_t treeFlags = treeFlagsArr[index];
        const bool composes = composesArr[index];
        // the foreground already presented this backing. refresh its own canvas
        // when it becomes exposed, even if the backing itself did not change.
        if (covered && backing.browserTree == covered && !(treeFlags & 1u)) {
            gFrameDevice->coveredTree = covered;
            presentedMask |= bit;
            continue;
        }
        const bool unifiedReveal =
                exitingUnified &&
                ((gFrameDevice->unifiedOnOverlay && index == overlayIdx) ||
                 (backing.browserTree &&
                  (backing.browserTree == gFrameDevice->unifiedTargetTree ||
                   backing.browserTree == gFrameDevice->unifiedCoveredTrees[0] ||
                   backing.browserTree == gFrameDevice->unifiedCoveredTrees[1])));
        const bool reveal =
                (backing.browserTree && backing.browserTree == gFrameDevice->coveredTree) ||
                unifiedReveal;
        if (!painted && !composes && !reveal) {
            continue;
        }
        // an offscreen target finishes in its backing, which its parent samples
        if ((visibleMask & bit) == 0) {
            presentedMask |= bit;
            continue;
        }
        if (!backing.canvasContext) {
            continue;
        }
        if (!encoder) {
            encoder = gFrameDevice->device.CreateCommandEncoder();
            if (!encoder) {
                return -1;
            }
        }
        WGPUTexture rawDst = peach_webgpu_canvas_texture(backing.canvasContext);
        if (!rawDst) {
            return -1;
        }
        const wgpu::Texture dst = wgpu::Texture::Acquire(rawDst);
        if (reveal && !painted && !composes && backing.browserTree) {
            const int drew = peach_browser_tree_compose_surface(
                    backing.browserTree, encoder.Get(), dst.Get(), epochMs, 0, 1);
            if (drew < 0) return -2;
            if (drew == 0) continue;
        } else if (backing.browserTree && (((treeFlags & 1u) != 0) || (!painted && !reveal))) {
            const int drew = peach_browser_tree_compose_borrowed(
                    backing.browserTree, encoder.Get(), dst.Get(), epochMs, &covered);
            if (drew < 0) {
                return -2;
            }
            if (drew == 0) {
                continue;
            }
            constexpr uint32_t kDrewHome = 32u;
            if (gFrameDevice->stepOpen &&
                !(peach_browser_tree_flags(backing.browserTree, backing.width, backing.height) &
                  kDrewHome)) {
                gFrameDevice->presentedCanvases[index] = {backing.browserTree, dst};
            }
        } else {
            wgpu::TexelCopyTextureInfo srcArgs;
            srcArgs.texture = backing.texture;
            wgpu::TexelCopyTextureInfo dstArgs;
            dstArgs.texture = dst;
            wgpu::Extent3D copySize = {backing.width, backing.height, 1};
            encoder.CopyTextureToTexture(&srcArgs, &dstArgs, &copySize);
        }
        if (backing.browserTree && backing.browserTree == gFrameDevice->coveredTree) {
            gFrameDevice->coveredTree = 0;
        }
        ++copied;
        if (painted || composes) {
            presentedMask |= bit;
        }
    }
    if (exitingUnified) {
        gFrameDevice->unifiedOnOverlay = false;
        gFrameDevice->unifiedQuietFrames = 0;
        gFrameDevice->unifiedTargetTree = 0;
        gFrameDevice->unifiedCoveredTrees[0] = 0;
        gFrameDevice->unifiedCoveredTrees[1] = 0;
    }
    return finishAndReturn();
}

}  // namespace

void GraphitePresentBatch::encode() {
    presented = encodePresentBatch(mask, visibleMask, epochMs, commands, copies);
}

extern "C" int peach_frame_graphite_submit_and_present(
        int mask, int visibleMask, double epochMs, int* outPresented) {
    if (!gFrameDevice) {
        if (outPresented) *outPresented = -1;
        return -1;
    }
    GraphitePresentBatch present{mask, visibleMask, epochMs, {}};
    const GraphiteRecordingSubmission submission = gFrameDevice->submitRecording(&present);
    if (present.presented >= 0 && present.commands && submission.submitted) {
        gFrameDevice->queue.Submit(1, &present.commands);
    }
    present.commands = nullptr;
    peach_browser_tree_after_submit();
    if (present.presented < 0 || !submission.submitted) gFrameDevice->forgetPresentedCanvases();
    gFrameDevice->lastPresentCopies = (present.presented >= 0 && submission.submitted)
            ? present.copies : 0;
    if (outPresented) *outPresented = present.presented;
    return (submission.submitted ? 1 : 0) | (submission.approximateMaskDraws > 0 ? 2 : 0);
}

extern "C" EMSCRIPTEN_KEEPALIVE int peach_frame_graphite_present_batch(
        int mask, int visibleMask, double epochMs) {
    wgpu::CommandBuffer commands;
    int copied = 0;
    const int presentedMask = encodePresentBatch(mask, visibleMask, epochMs, commands, copied);
    if (presentedMask < 0) {
        commands = nullptr;
        peach_browser_tree_after_submit();
        return presentedMask;
    }
    if (commands) {
        gFrameDevice->queue.Submit(1, &commands);
    }
    commands = nullptr;
    peach_browser_tree_after_submit();
    gFrameDevice->lastPresentCopies = copied;
    return presentedMask;
}

extern "C" void peach_frame_graphite_step(int open) {
    if (!gFrameDevice) return;
    gFrameDevice->stepOpen = open != 0;
    gFrameDevice->forgetPresentedCanvases();
}

// borrowed until the step ends. null when the canvas shows more than this tree.
extern "C" WGPUTexture peach_frame_graphite_presented_canvas(int tree) {
    if (!gFrameDevice || !tree) return nullptr;
    for (const auto& canvas : gFrameDevice->presentedCanvases) {
        if (canvas.tree == tree) return canvas.texture.Get();
    }
    return nullptr;
}

extern "C" EMSCRIPTEN_KEEPALIVE int peach_frame_graphite_last_present_copies() {
    return gFrameDevice ? gFrameDevice->lastPresentCopies : 0;
}

extern "C" EMSCRIPTEN_KEEPALIVE void peach_frame_graphite_release_texture(WGPUTexture texture) {
    if (texture) {
        wgpuTextureRelease(texture);
    }
}

void graphiteDawnInstrumentationCallback(void* context,
                                         skgpu::graphite::DawnInstrumentationEvent event,
                                         uint64_t cpuMicros,
                                         uint64_t count) {
    static_cast<GraphiteDeviceContext*>(context)->recordDawnEvent(event, cpuMicros, count);
}

void graphitePipelineCachingCallback(void* context,
                                     skgpu::graphite::ContextOptions::PipelineCacheOp op,
                                     const std::string&,
                                     uint32_t,
                                     bool fromPrecompile,
                                     sk_sp<SkData> pipelineData) {
    auto* deviceContext = static_cast<GraphiteDeviceContext*>(context);
    if (op == skgpu::graphite::ContextOptions::PipelineCacheOp::kPipelineFound) {
        ++deviceContext->counters.pipelineCacheHits;
        // the only proof a shipped precompile artifact is doing anything: one
        // that loaded and then matched nothing looks exactly like one that
        // worked without this.
        if (fromPrecompile) {
            ++deviceContext->counters.precompiledPipelineHits;
        }
        return;
    }
    ++deviceContext->counters.pipelineCacheMisses;
    if (fromPrecompile) {
        return;
    }
    // Skia passes null for a Pipeline it cannot serialize; those stay
    // compile-on-demand and are counted so the gap is visible.
    if (pipelineData) {
        deviceContext->capturedPipelines.push_back(std::move(pipelineData));
    } else {
        ++deviceContext->counters.unserializablePipelines;
    }
}

// a phone keeps a shared bitmap no larger than it needs to cover the longest device
// screen (2752 px) at full sharpness, so a wallpaper far past that uploads halved.
static int sharedPixelHalvings(const peach_pixel_surface::Pixels& pixels) {
    if (pixels.format == peach_pixel_surface::Format::alpha8) return 0;
    int halvings = 0;
    while ((std::min(pixels.width, pixels.height) >> (halvings + 1)) >= 2752) ++halvings;
    return halvings;
}

// box filters premultiplied pixels in bands, so the full bitmap is never copied.
static bool uploadHalved(const wgpu::Queue& queue, const wgpu::Texture& texture,
                         const peach_pixel_surface::Pin& pin, int halvings) {
    const auto& pixels = pin.pixels();
    const uint32_t step = 1u << halvings, width = pixels.width >> halvings;
    const uint32_t height = pixels.height >> halvings, band = std::min(height, 32u);
    const uint32_t shift = 2 * halvings, half = 1u << (shift - 1);
    std::vector<uint8_t> rows(size_t(pixels.stride) * step * band), out(size_t(width) * 4 * band);
    wgpu::TexelCopyTextureInfo destination;
    destination.texture = texture;
    wgpu::TexelCopyBufferLayout layout;
    layout.bytesPerRow = width * 4;
    for (uint32_t top = 0; top < height; top += band) {
        const uint32_t count = std::min(band, height - top);
        if (!pin.copyRows(top << halvings, count << halvings, rows.data())) return false;
        for (uint32_t y = 0; y < count; ++y) {
            const uint8_t* source = rows.data() + size_t(pixels.stride) * (y << halvings);
            uint8_t* target = out.data() + size_t(width) * 4 * y;
            for (uint32_t x = 0; x < width; ++x) {
                for (uint32_t channel = 0; channel < 4; ++channel) {
                    uint32_t sum = half;
                    for (uint32_t dy = 0; dy < step; ++dy)
                        for (uint32_t dx = 0; dx < step; ++dx)
                            sum += source[size_t(dy) * pixels.stride + ((x << halvings) + dx) * 4 + channel];
                    target[x * 4 + channel] = uint8_t(sum >> shift);
                }
            }
        }
        destination.origin = {0, top, 0};
        layout.rowsPerImage = count;
        const wgpu::Extent3D extent{width, count, 1};
        queue.WriteTexture(&destination, out.data(), size_t(width) * 4 * count, &layout, &extent);
    }
    return true;
}

static GraphiteDeviceContext* makeGraphiteDeviceContext(
        const wgpu::Device& device,
        const wgpu::Queue& queue,
        SkRuntimeEffect* const* knownRuntimeEffectList,
        int knownRuntimeEffectCount,
        int textureBindGroupCacheCapacity) {
    if (!device || !queue) {
        return nullptr;
    }

    auto deviceContext = std::make_unique<GraphiteDeviceContext>();
    deviceContext->device = device;
    deviceContext->queue = queue;
    deviceContext->counters.deviceIdentityChecks = 1;
    deviceContext->counters.queueIdentityChecks = 1;
    deviceContext->counters.sameDeviceVerified = true;
    deviceContext->counters.sameQueueVerified = true;

    std::vector<sk_sp<SkRuntimeEffect>> knownRuntimeEffects;
    knownRuntimeEffects.reserve(knownRuntimeEffectCount);
    for (int index = 0; index < knownRuntimeEffectCount; ++index) {
        sk_sp<SkRuntimeEffect> effect = sk_ref_sp(knownRuntimeEffectList[index]);
        if (!effect) {
            return nullptr;
        }
        knownRuntimeEffects.push_back(std::move(effect));
    }

    skgpu::graphite::DawnBackendContext backendContext;
    backendContext.fDevice = deviceContext->device;
    backendContext.fQueue = deviceContext->queue;
    backendContext.fTextureBindGroupCacheCapacity = textureBindGroupCacheCapacity;
    backendContext.fInstrumentationContext = deviceContext.get();
    backendContext.fInstrumentationCallback = graphiteDawnInstrumentationCallback;

    deviceContext->constrainedMemory = gConstrainedMemory;
    skgpu::graphite::ContextOptions contextOptions;
    contextOptions.fGpuBudgetInBytes = GraphiteDeviceContext::effectiveContextBudgetFor(
            GraphiteDeviceContext::kDefaultDeviceBudget, deviceContext->constrainedMemory);
    contextOptions.fRequireOrderedRecordings = true;
    // browser webgpu has no partial resolve or transient attachments, so graphite's
    // default 4x msaa for paths and aa clips costs every surface a full-size
    // multisample color and depth-stencil target plus emulated load and resolve
    // passes. one sample selects the raster atlas: paths and clip masks draw with
    // analytic coverage and no msaa attachment exists.
    contextOptions.fInternalMultisampleCount = skgpu::graphite::SampleCount::k1;
    contextOptions.fPipelineCallbackContext = deviceContext.get();
    contextOptions.fPipelineCachingCallback = graphitePipelineCachingCallback;
    contextOptions.fUserDefinedKnownRuntimeEffects = {knownRuntimeEffects};
    deviceContext->context = skgpu::graphite::ContextFactory::MakeDawn(backendContext,
                                                                        contextOptions);
    if (!deviceContext->context) {
        return nullptr;
    }

    deviceContext->imageProvider = sk_sp<GraphiteImageProvider>(
            new GraphiteImageProvider(&deviceContext->counters));
    skgpu::graphite::RecorderOptions recorderOptions;
    recorderOptions.fGpuBudgetInBytes = GraphiteDeviceContext::effectiveRecorderBudgetFor(
            GraphiteDeviceContext::kDefaultDeviceBudget, deviceContext->constrainedMemory);
    recorderOptions.fRequireOrderedRecordings = true;
    recorderOptions.fImageProvider = deviceContext->imageProvider;
    deviceContext->recorder = deviceContext->context->makeRecorder(recorderOptions);
    if (!deviceContext->recorder) {
        return nullptr;
    }
    deviceContext->imageProvider->setMaxBytes(
            GraphiteDeviceContext::effectiveImageProviderBudgetFor(
                    GraphiteDeviceContext::kDefaultDeviceBudget,
                    deviceContext->constrainedMemory));
    gFrameDevice = deviceContext.get();
    peach_pixel_surface::maxImageSide = deviceContext->recorder->maxTextureSize();
    peach_pixel_surface::makeImage = [](const peach_pixel_surface::Pin& pin) -> SkImage* {
        if (!gFrameDevice || gFrameDevice->isDeviceLost()) return nullptr;
        // the uploaded texture is independent of the guest pin and immutable for its revision
        return gFrameDevice->imageProvider->findOrCreate({pin.reference()}, [&]() -> sk_sp<SkImage> {
            const auto& pixels = pin.pixels();
            const int halvings = gFrameDevice->constrainedMemory ? sharedPixelHalvings(pixels) : 0;
            const uint32_t width = pixels.width >> halvings, height = pixels.height >> halvings;
            wgpu::TextureDescriptor descriptor;
            descriptor.size = {width, height, 1};
            descriptor.usage = wgpu::TextureUsage::CopyDst | wgpu::TextureUsage::TextureBinding;
            using Format = peach_pixel_surface::Format;
            switch (pixels.format) {
                case Format::rgba8: descriptor.format = wgpu::TextureFormat::RGBA8Unorm; break;
                case Format::bgra8: descriptor.format = wgpu::TextureFormat::BGRA8Unorm; break;
                case Format::alpha8: descriptor.format = wgpu::TextureFormat::R8Unorm; break;
            }
            const auto texture = gFrameDevice->device.CreateTexture(&descriptor);
            if (!texture ||
                !(halvings ? uploadHalved(gFrameDevice->queue, texture, pin, halvings)
                           : pin.upload(static_cast<uint32_t>(
                                 reinterpret_cast<uintptr_t>(texture.Get()))))) {
                if (texture) texture.Destroy();
                return nullptr;
            }
            WGPUTexture raw = texture.Get();
            wgpuTextureAddRef(raw);
            return gFrameDevice->makeImageFromTexture(raw, int(descriptor.format),
                width, height, (pixels.flags & peach_pixel_surface::kOpaque) != 0,
                [](void* ctx) {
                    WGPUTexture tex = static_cast<WGPUTexture>(ctx);
                    if (!tex) return;
                    wgpuTextureDestroy(tex);
                    wgpuTextureRelease(tex);
                },
                raw,
                (pixels.flags & peach_pixel_surface::kDisplayP3) != 0);
        }).release();
    };
    return deviceContext.release();
}

bool peachGraphitePipelineReady(const uint8_t* bytes, size_t size) {
    if (!gFrameDevice || !gFrameDevice->context) return false;
    skgpu::graphite::RenderPassDesc pass;
    return gFrameDevice->readyPipeline(bytes, size, &pass) != nullptr;
}

// a captured pass includes load and store ops. only dawn knows which ones
// affect pipeline compatibility (e.g. loading a multisample resolve).
std::string peachGraphitePipelineKey(const uint8_t* bytes, size_t size) {
    if (gFrameDevice && gFrameDevice->context) {
        skgpu::graphite::RenderPassDesc pass;
        auto key = gFrameDevice->pipelineKey(bytes, size, &pass);
        if (key.isValid()) {
            return {reinterpret_cast<const char*>(key.data()), key.dataSize()};
        }
    }
    // invalid descriptors must reach precompile and be rejected individually.
    return std::string(1, '\0').append(reinterpret_cast<const char*>(bytes), size);
}

extern "C" {

EMSCRIPTEN_KEEPALIVE GraphiteDeviceContext* peach_ck_graphite_make_device_context(
        WGPUDevice deviceHandle,
        WGPUQueue queueHandle,
        SkRuntimeEffect* const* knownRuntimeEffects,
        int knownRuntimeEffectCount,
        int textureBindGroupCacheCapacity) {
    const auto device = wgpu::Device::Acquire(deviceHandle);
    const auto queue = wgpu::Queue::Acquire(queueHandle);
    if (!device || !queue || !knownRuntimeEffects || knownRuntimeEffectCount <= 0) return nullptr;
    return makeGraphiteDeviceContext(device,
                                     queue,
                                     knownRuntimeEffects,
                                     knownRuntimeEffectCount,
                                     textureBindGroupCacheCapacity);
}

EMSCRIPTEN_KEEPALIVE void peach_ck_graphite_destroy(GraphiteDeviceContext* context) {
    if (!context) return;
    context->destroy();
    delete context;
}

EMSCRIPTEN_KEEPALIVE void peach_ck_graphite_mark_device_lost(GraphiteDeviceContext* context) {
    if (context) context->markDeviceLost();
}

EMSCRIPTEN_KEEPALIVE void peach_ck_graphite_begin_profile(GraphiteDeviceContext* context) {
    if (context) context->beginProfileMeasurement();
}

EMSCRIPTEN_KEEPALIVE const double* peach_ck_graphite_finish_profile(GraphiteDeviceContext* context) {
    const auto maxima = context->finishProfileMeasurement();
    context->frameResult[0] = maxima.submissionGpuLatencyMaxMicros;
    context->frameResult[1] = maxima.submissionRetireLagMaxMicros;
    context->frameResult[2] = maxima.submissionDepthMax;
    return context->frameResult;
}

EMSCRIPTEN_KEEPALIVE int peach_ck_graphite_precompile_pipelines(
        GraphiteDeviceContext* context, const uint8_t* data, size_t length) {
    return context ? context->precompilePipelines(reinterpret_cast<uintptr_t>(data), length) : 0;
}

EMSCRIPTEN_KEEPALIVE int peach_ck_graphite_warm_pipelines(
        GraphiteDeviceContext* context, const uint8_t* data, size_t length) {
    return context ? context->warmPipelines(reinterpret_cast<uintptr_t>(data), length) : -1;
}

EMSCRIPTEN_KEEPALIVE const double* peach_ck_graphite_capture_pipeline_blobs(
        GraphiteDeviceContext* context) {
    const auto data = context->capturePipelineBlobs();
    context->frameResult[0] = static_cast<double>(reinterpret_cast<uintptr_t>(data->data()));
    context->frameResult[1] = static_cast<double>(data->size());
    return context->frameResult;
}

EMSCRIPTEN_KEEPALIVE const double* peach_ck_graphite_residency_report(
        GraphiteDeviceContext* context) {
    const auto& json = context->residencyReportJson();
    context->frameResult[0] = static_cast<double>(reinterpret_cast<uintptr_t>(json.data()));
    context->frameResult[1] = static_cast<double>(json.size());
    return context->frameResult;
}

EMSCRIPTEN_KEEPALIVE GraphiteDeviceContext* peach_ck_graphite_context(
        WGPUDevice deviceHandle,
        SkRuntimeEffect* const* knownRuntimeEffects,
        int knownRuntimeEffectCount,
        int textureBindGroupCacheCapacity) {
    const auto device = wgpu::Device::Acquire(deviceHandle);
    if (!device || !knownRuntimeEffects || knownRuntimeEffectCount <= 0) return nullptr;
    return makeGraphiteDeviceContext(device,
                                     device.GetQueue(),
                                     knownRuntimeEffects,
                                     knownRuntimeEffectCount,
                                     textureBindGroupCacheCapacity);
}

EMSCRIPTEN_KEEPALIVE bool peach_ck_graphite_context_release(GraphiteDeviceContext* context) {
    if (!context->checkAsyncWorkCompletion() && !context->isDeviceLost()) return false;
    delete context;
    return true;
}

EMSCRIPTEN_KEEPALIVE const double* peach_ck_graphite_submit(GraphiteDeviceContext* context) {
    const auto result = context->submitRecording();
    context->frameResult[0] = result.submitted;
    context->frameResult[1] = result.insertedRecordings;
    context->frameResult[2] = result.approximateMaskDraws;
    return context->frameResult;
}

EMSCRIPTEN_KEEPALIVE const double* peach_ck_graphite_poll(GraphiteDeviceContext* context) {
    const auto result = context->pollOutstandingSubmissionDepth();
    context->frameResult[0] = result.outstandingDepth;
    context->frameResult[1] = result.submissionsCompleted;
    context->frameResult[2] = result.submissionsRetired;
    context->frameResult[3] = result.deviceLost;
    return context->frameResult;
}

EMSCRIPTEN_KEEPALIVE const char* peach_ck_graphite_stats_fields() {
#define GRAPHITE_NAME_FIELD(type, name) #name "\n"
    return GRAPHITE_STATS_FIELDS(GRAPHITE_NAME_FIELD);
#undef GRAPHITE_NAME_FIELD
}

EMSCRIPTEN_KEEPALIVE void peach_ck_graphite_set_whole_mask_resampling(GraphiteDeviceContext* context, bool enabled) {
    context->setWholeMaskResampling(enabled);
}

EMSCRIPTEN_KEEPALIVE void peach_ck_graphite_set_cache_budget(GraphiteDeviceContext* context, size_t bytes,
                                                             bool reuseGlassCaptures,
                                                             bool roundGlassFields) {
    context->reuseGlassCaptures = reuseGlassCaptures;
    context->roundGlassFields = roundGlassFields;
    context->setMaxBudgetedBytes(bytes);
}

bool peach_graphite_reuses_glass_captures(const skgpu::graphite::Recorder* recorder) {
    return gFrameDevice && gFrameDevice->recorder.get() == recorder && gFrameDevice->reuseGlassCaptures;
}

bool peach_graphite_rounds_glass_fields(const skgpu::graphite::Recorder* recorder) {
    return gFrameDevice && gFrameDevice->recorder.get() == recorder && gFrameDevice->roundGlassFields;
}

EMSCRIPTEN_KEEPALIVE void peach_ck_graphite_perform_deferred_cleanup(GraphiteDeviceContext* context, int ageMs) {
    context->performDeferredCleanup(ageMs);
}

EMSCRIPTEN_KEEPALIVE void peach_ck_graphite_free_gpu_resources(GraphiteDeviceContext* context) {
    context->freeGpuResources();
}

EMSCRIPTEN_KEEPALIVE void peach_ck_graphite_set_replay_instrumentation(GraphiteDeviceContext* context, bool enabled) {
    context->setReplayInstrumentationEnabled(enabled);
}

EMSCRIPTEN_KEEPALIVE const double* peach_ck_graphite_read_stats(GraphiteDeviceContext* context) {
    const auto stats = context->getStats();
    auto* value = context->frameStats;
#define GRAPHITE_WRITE_FIELD(type, name) *value++ = stats.name;
    GRAPHITE_STATS_FIELDS(GRAPHITE_WRITE_FIELD)
#undef GRAPHITE_WRITE_FIELD
    return context->frameStats;
}

EMSCRIPTEN_KEEPALIVE bool peach_ck_graphite_is_device_lost(GraphiteDeviceContext* context) {
    return context->isDeviceLost();
}

EMSCRIPTEN_KEEPALIVE bool peach_ck_graphite_check_async_work(GraphiteDeviceContext* context) {
    return context->checkAsyncWorkCompletion();
}

EMSCRIPTEN_KEEPALIVE bool peach_ck_graphite_pipelines_pending(GraphiteDeviceContext* context) {
    return !context->checkAsyncWorkCompletion() && context->hasPendingPipelineCompiles();
}

// a surface over a texture the caller imported with WebGPU.importJsTexture,
// whose reference it takes
EMSCRIPTEN_KEEPALIVE SkSurface* peach_ck_graphite_texture_surface(
        GraphiteDeviceContext* deviceContext, WGPUTexture texture, int width, int height) {
    const wgpu::Texture acquired = wgpu::Texture::Acquire(texture);
    if (!deviceContext) {
        return nullptr;
    }
    return deviceContext->createTextureSurface(acquired, width, height).release();
}

// an image over an imported texture. releaseId, when nonzero, names the
// javascript callback the texture's release runs, exactly once, including
// when no image comes back
EMSCRIPTEN_KEEPALIVE SkImage* peach_ck_graphite_texture_image(GraphiteDeviceContext* deviceContext,
                                                              WGPUTexture texture,
                                                              int textureFormat,
                                                              int width,
                                                              int height,
                                                              int opaque,
                                                              int releaseId) {
    const wgpu::Texture acquired = wgpu::Texture::Acquire(texture);
    if (!deviceContext) {
        if (releaseId != 0) {
            graphiteTextureImageReleased(releaseId);
        }
        return nullptr;
    }
    return deviceContext
            ->makeImageFromTexture(acquired.Get(), textureFormat, width, height, opaque != 0,
                                   releaseId != 0 ? releaseGraphiteTextureImage : nullptr,
                                   reinterpret_cast<void*>(static_cast<intptr_t>(releaseId)))
            .release();
}

// an 8-bit biplanar 4:2:0 image over two imported plane views. colorSpace is a
// CanvasKit ColorSpace value, or -1 when the source carries none; releaseId
// follows peach_ck_graphite_texture_image
EMSCRIPTEN_KEEPALIVE SkImage* peach_ck_graphite_yuva_texture_image(
        GraphiteDeviceContext* deviceContext,
        WGPUTextureView yView,
        WGPUTextureView uvView,
        int width,
        int height,
        int yuvColorSpace,
        int sitingX,
        int sitingY,
        int colorSpace,
        int releaseId) {
    const wgpu::TextureView y = wgpu::TextureView::Acquire(yView);
    const wgpu::TextureView uv = wgpu::TextureView::Acquire(uvView);
    if (!deviceContext) {
        if (releaseId != 0) {
            graphiteTextureImageReleased(releaseId);
        }
        return nullptr;
    }
    return deviceContext
            ->makeImageFromYUVATextureViews(y,
                                            uv,
                                            width,
                                            height,
                                            static_cast<SkYUVColorSpace>(yuvColorSpace),
                                            static_cast<SkYUVAInfo::Siting>(sitingX),
                                            static_cast<SkYUVAInfo::Siting>(sitingY),
                                            colorSpace < 0
                                                    ? nullptr
                                                    : peach_canvaskit::colorSpace(colorSpace),
                                            releaseId)
            .release();
}

WGPUDevice peach_graphite_device() {
    return gFrameDevice ? gFrameDevice->device.Get() : nullptr;
}

WGPUQueue peach_graphite_queue() {
    return gFrameDevice ? gFrameDevice->queue.Get() : nullptr;
}

int peach_graphite_is_device_lost() {
    return (!gFrameDevice || gFrameDevice->isDeviceLost()) ? 1 : 0;
}

int peach_graphite_submit_detail(int* outInserted, int* outApprox) {
    if (!gFrameDevice) return -1;
    const GraphiteRecordingSubmission submission = gFrameDevice->submitRecording();
    if (outInserted) *outInserted = submission.insertedRecordings;
    if (outApprox) *outApprox = submission.approximateMaskDraws;
    return submission.submitted ? 1 : 0;
}

int peach_graphite_poll_detail(double* out4) {
    if (!gFrameDevice || !out4) return 0;
    const GraphiteOutstandingSubmissionPoll poll = gFrameDevice->pollOutstandingSubmissionDepth();
    out4[0] = poll.outstandingDepth;
    out4[1] = poll.submissionsCompleted;
    out4[2] = poll.submissionsRetired;
    out4[3] = poll.deviceLost ? 1.0 : 0.0;
    return 1;
}

void peach_graphite_set_whole_mask_resampling(int enabled) {
    if (gFrameDevice) gFrameDevice->setWholeMaskResampling(enabled != 0);
}

void peach_graphite_set_cache_budget(size_t bytes) {
    if (gFrameDevice) gFrameDevice->setMaxBudgetedBytes(bytes);
}

void peach_graphite_set_constrained_memory(int constrained) {
    gConstrainedMemory = constrained != 0;
    if (gFrameDevice) {
        gFrameDevice->constrainedMemory = gConstrainedMemory;
        gFrameDevice->setMaxBudgetedBytes(gFrameDevice->lastTotalBudgetBytes);
    }
}

void peach_graphite_enforce_cache_budget() {
    if (!gFrameDevice || gFrameDevice->destroyed || !gFrameDevice->context ||
        !gFrameDevice->recorder) {
        return;
    }
    gFrameDevice->setMaxBudgetedBytes(gFrameDevice->lastTotalBudgetBytes);
}

void peach_graphite_perform_deferred_cleanup(int ageMs) {
    if (gFrameDevice) gFrameDevice->performDeferredCleanup(ageMs);
}

void peach_graphite_free_gpu_resources() {
    if (gFrameDevice) gFrameDevice->freeGpuResources();
}

void peach_graphite_cache_bytes(double* out6) {
    if (!out6) return;
    if (!gFrameDevice || !gFrameDevice->context || !gFrameDevice->recorder) {
        std::memset(out6, 0, sizeof(double) * 6);
        return;
    }
    out6[0] = static_cast<double>(gFrameDevice->context->currentBudgetedBytes());
    out6[1] = static_cast<double>(gFrameDevice->context->currentPurgeableBytes());
    out6[2] = static_cast<double>(gFrameDevice->context->maxBudgetedBytes());
    out6[3] = static_cast<double>(gFrameDevice->recorder->currentBudgetedBytes());
    out6[4] = static_cast<double>(gFrameDevice->recorder->currentPurgeableBytes());
    out6[5] = static_cast<double>(gFrameDevice->recorder->maxBudgetedBytes());
}

void peach_graphite_creation_counters(double* out10) {
    if (!out10) return;
    if (!gFrameDevice) {
        std::memset(out10, 0, sizeof(double) * 10);
        return;
    }
    const auto& c = gFrameDevice->counters;
    out10[0] = static_cast<double>(c.shaderModuleCreations);
    out10[1] = static_cast<double>(c.renderPipelineCreations);
    out10[2] = static_cast<double>(c.shaderModuleCreationCpuMicros);
    out10[3] = static_cast<double>(c.renderPipelineCreationCpuMicros);
    out10[4] = static_cast<double>(c.recorderSnapCpuMicros);
    out10[5] = static_cast<double>(c.recordingInsertionCpuMicros);
    out10[6] = static_cast<double>(c.commandBufferFinishCpuMicros);
    out10[7] = static_cast<double>(c.queueSubmissionCpuMicros);
    out10[8] = static_cast<double>(c.pipelineCacheHits);
    out10[9] = static_cast<double>(c.pipelineCacheMisses);
}

SkSurface* peach_graphite_make_texture_surface(WGPUTexture texture, int width, int height) {
    if (!gFrameDevice || !texture) return nullptr;
    wgpuTextureAddRef(texture);
    const wgpu::Texture acquired = wgpu::Texture::Acquire(texture);
    return gFrameDevice->createTextureSurface(acquired, width, height).release();
}

SkImage* peach_graphite_make_texture_image(
        WGPUTexture texture, int textureFormat, int width, int height, int opaque,
        void (*releaseProc)(void*), void* releaseCtx) {
    if (!gFrameDevice) {
        if (releaseProc) releaseProc(releaseCtx);
        return nullptr;
    }
    return gFrameDevice->makeImageFromTexture(texture, textureFormat, width, height, opaque != 0,
                                              releaseProc, releaseCtx).release();
}

const char* peach_graphite_residency_report_json() {
    return gFrameDevice ? gFrameDevice->residencyReportJson().c_str() : "{}";
}

void peach_graphite_begin_profile() {
    if (gFrameDevice) gFrameDevice->beginProfileMeasurement();
}

void peach_graphite_finish_profile(double* out3) {
    if (!out3) return;
    if (!gFrameDevice) {
        std::memset(out3, 0, sizeof(double) * 3);
        return;
    }
    const auto maxima = gFrameDevice->finishProfileMeasurement();
    out3[0] = maxima.submissionGpuLatencyMaxMicros;
    out3[1] = maxima.submissionRetireLagMaxMicros;
    out3[2] = maxima.submissionDepthMax;
}

int peach_graphite_precompile_bytes(const uint8_t* data, size_t length) {
    return gFrameDevice ? gFrameDevice->precompilePipelines(reinterpret_cast<uintptr_t>(data), length) : 0;
}

int peach_graphite_warm_bytes(const uint8_t* data, size_t length) {
    return gFrameDevice ? gFrameDevice->warmPipelines(reinterpret_cast<uintptr_t>(data), length) : -1;
}

int peach_graphite_pipelines_pending() {
    if (!gFrameDevice) return 0;
    gFrameDevice->checkAsyncWorkCompletion();
    return static_cast<int>(gFrameDevice->counters.asyncPipelineCompilesPending);
}

// a surface marked before the frame's snap compiles missing pipelines asynchronously and
// leaves its draw out of the frame instead (PipelineManager.h)
void peach_graphite_defer_uncompiled(SkSurface* surface) {
    skgpu::graphite::DeferUncompiledPipelines(
            static_cast<skgpu::graphite::Surface*>(surface)->target().proxy());
}

int peach_graphite_skipped_uncompiled(SkSurface* surface) {
    return skgpu::graphite::SkippedForUncompiledPipelines(
            static_cast<skgpu::graphite::Surface*>(surface)->target().proxy());
}

int peach_graphite_uncompiled_pending(SkSurface* surface) {
    if (gFrameDevice) gFrameDevice->checkAsyncWorkCompletion();
    return skgpu::graphite::UncompiledPipelinesPending(
            static_cast<skgpu::graphite::Surface*>(surface)->target().proxy());
}

}  // extern "C"

#endif  // CK_ENABLE_WEBGPU
