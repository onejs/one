#include "modules/canvaskit/peach/frame-breakdown.h"
/*
 * Copyright 2022 Google LLC
 *
 * Use of this source code is governed by a BSD-style license that can be
 * found in the LICENSE file.
 */

#include "src/gpu/graphite/dawn/DawnQueueManager.h"

#include "src/gpu/graphite/dawn/DawnAsyncWait.h"
#include "src/gpu/graphite/dawn/DawnCommandBuffer.h"
#include "src/gpu/graphite/dawn/DawnGraphiteUtils.h"
#include "src/gpu/graphite/dawn/DawnResourceProvider.h"
#include "src/gpu/graphite/dawn/DawnSharedContext.h"

#include <chrono>

namespace skgpu::graphite {

static uint64_t DawnNowMicros() {
    return static_cast<uint64_t>(
            std::chrono::duration_cast<std::chrono::microseconds>(
                    std::chrono::steady_clock::now().time_since_epoch())
                    .count());
}

namespace {
#if defined(__EMSCRIPTEN__)
// GpuWorkSubmission with AsyncWait. This is useful for wasm where wgpu::Future
// is not available yet.
class DawnWorkSubmissionWithAsyncWait final : public GpuWorkSubmission {
public:
    DawnWorkSubmissionWithAsyncWait(std::unique_ptr<CommandBuffer> cmdBuffer,
                                    DawnQueueManager* queueManager,
                                    const DawnSharedContext* sharedContext,
                                    bool timed,
                                    uint64_t submitMicros);
    ~DawnWorkSubmissionWithAsyncWait() override;

private:
    bool onIsFinished(const SharedContext* sharedContext) override;
    void onWaitUntilFinished(const SharedContext* sharedContext) override;

    // the submitted-work-done callback owns a raw pointer to this, so it has to live as long as
    // the submission does. the submission is only destroyed after the wait has been signalled,
    // which is the same lifetime rule the plain DawnAsyncWait already relied on.
    struct AsyncWaitWithTiming {
        explicit AsyncWaitWithTiming(const DawnSharedContext* sharedContext,
                                     bool timed,
                                     uint64_t submitMicros)
                : fAsyncWait(sharedContext)
                , fSharedContext(sharedContext)
                , fTimed(timed)
                , fSubmitMicros(submitMicros) {}

        DawnAsyncWait fAsyncWait;
        const DawnSharedContext* fSharedContext;
        // whether cpu timing was on when this was submitted. an untimed submission still counts
        // as completed and retired, it just carries no latency sample (count 0).
        bool fTimed;
        bool fCompleted = false;
        uint64_t fSubmitMicros;
        uint64_t fCallbackMicros = 0;
    };

    AsyncWaitWithTiming fWait;
};

DawnWorkSubmissionWithAsyncWait::DawnWorkSubmissionWithAsyncWait(
        std::unique_ptr<CommandBuffer> cmdBuffer,
        DawnQueueManager* queueManager,
        const DawnSharedContext* sharedContext,
        bool timed,
        uint64_t submitMicros)
        : GpuWorkSubmission(std::move(cmdBuffer), queueManager)
        , fWait(sharedContext, timed, submitMicros) {
    queueManager->dawnQueue().OnSubmittedWorkDone(
            wgpu::CallbackMode::AllowSpontaneous,
            [](wgpu::QueueWorkDoneStatus, wgpu::StringView, AsyncWaitWithTiming* wait) {
                wait->fCompleted = true;
                if (wait->fTimed) {
                    wait->fCallbackMicros = DawnNowMicros();
                }
                wait->fSharedContext->recordInstrumentation(
                        DawnInstrumentationEvent::kSubmissionCompleted,
                        wait->fTimed ? wait->fCallbackMicros - wait->fSubmitMicros : 0,
                        wait->fTimed ? 1 : 0);
                wait->fAsyncWait.signal();
            },
            &fWait);
}

DawnWorkSubmissionWithAsyncWait::~DawnWorkSubmissionWithAsyncWait() {
    // a submission destroyed without its callback having fired is a context teardown, not a
    // retirement, and has no meaningful lag to report.
    if (fWait.fCompleted) {
        fWait.fSharedContext->recordInstrumentation(
                DawnInstrumentationEvent::kSubmissionRetired,
                fWait.fTimed ? DawnNowMicros() - fWait.fCallbackMicros : 0,
                fWait.fTimed ? 1 : 0);
    }
}

bool DawnWorkSubmissionWithAsyncWait::onIsFinished(const SharedContext*) {
    return fWait.fAsyncWait.yieldAndCheck();
}

void DawnWorkSubmissionWithAsyncWait::onWaitUntilFinished(const SharedContext*) {
    fWait.fAsyncWait.busyWait();
}

#else

// The version with wgpu::Future. This is not available in wasm yet so we have
// to guard behind #if
class DawnWorkSubmissionWithFuture final : public GpuWorkSubmission {
public:
    DawnWorkSubmissionWithFuture(std::unique_ptr<CommandBuffer> cmdBuffer,
                                 DawnQueueManager* queueManager);

private:
    bool onIsFinished(const SharedContext* sharedContext) override;
    void onWaitUntilFinished(const SharedContext* sharedContext) override;

    wgpu::Future fSubmittedWorkDoneFuture;
};

DawnWorkSubmissionWithFuture::DawnWorkSubmissionWithFuture(std::unique_ptr<CommandBuffer> cmdBuffer,
                                                           DawnQueueManager* queueManager)
        : GpuWorkSubmission(std::move(cmdBuffer), queueManager) {
    fSubmittedWorkDoneFuture = queueManager->dawnQueue().OnSubmittedWorkDone(
            wgpu::CallbackMode::WaitAnyOnly, [](wgpu::QueueWorkDoneStatus, wgpu::StringView) {});
}

bool DawnWorkSubmissionWithFuture::onIsFinished(const SharedContext* sharedContext) {
    wgpu::FutureWaitInfo waitInfo{};
    waitInfo.future = fSubmittedWorkDoneFuture;
    const auto& instance = static_cast<const DawnSharedContext*>(sharedContext)->instance();
    if (instance.WaitAny(1, &waitInfo, /*timeoutNS=*/0) != wgpu::WaitStatus::Success) {
        return false;
    }

    return waitInfo.completed;
}

void DawnWorkSubmissionWithFuture::onWaitUntilFinished(const SharedContext* sharedContext) {
    wgpu::FutureWaitInfo waitInfo{};
    waitInfo.future = fSubmittedWorkDoneFuture;
    const auto& instance = static_cast<const DawnSharedContext*>(sharedContext)->instance();
    [[maybe_unused]] auto status =
            instance.WaitAny(1, &waitInfo, /*timeoutNS=*/std::numeric_limits<uint64_t>::max());
    SkASSERT(status == wgpu::WaitStatus::Success);
    SkASSERT(waitInfo.completed);
}
#endif  // defined(__EMSCRIPTEN__)
} // namespace

DawnQueueManager::DawnQueueManager(wgpu::Queue queue, const SharedContext* sharedContext)
        : QueueManager(sharedContext), fQueue(std::move(queue)) {}

void DawnQueueManager::tick() const { this->dawnSharedContext()->tick(); }

const DawnSharedContext* DawnQueueManager::dawnSharedContext() const {
    return static_cast<const DawnSharedContext*>(fSharedContext);
}

std::unique_ptr<CommandBuffer> DawnQueueManager::getNewCommandBuffer(
        ResourceProvider* resourceProvider, Protected) {
    return DawnCommandBuffer::Make(dawnSharedContext(),
                                   static_cast<DawnResourceProvider*>(resourceProvider));
}

bool DawnQueueManager::insertPhaseTimingEnabled() const {
    return this->dawnSharedContext()->cpuTimingEnabled();
}

void DawnQueueManager::recordInsertPhase(InsertPhase phase, uint64_t cpuMicros) const {
    DawnInstrumentationEvent event;
    switch (phase) {
        case InsertPhase::kCommandBufferSetup:
            event = DawnInstrumentationEvent::kInsertCommandBufferSetup;
            break;
        case InsertPhase::kDeferredTargetSetup:
            event = DawnInstrumentationEvent::kInsertDeferredTargetSetup;
            break;
        case InsertPhase::kLazyProxyInstantiation:
            event = DawnInstrumentationEvent::kInsertLazyProxyInstantiation;
            break;
        case InsertPhase::kAddCommands:
            event = DawnInstrumentationEvent::kInsertAddCommands;
            break;
    }
    this->dawnSharedContext()->recordInstrumentation(event, cpuMicros);
}

QueueManager::OutstandingSubmission DawnQueueManager::onSubmitToGpu(const SubmitInfo&) {
    SkASSERT(fCurrentCommandBuffer);
    DawnCommandBuffer* dawnCmdBuffer = static_cast<DawnCommandBuffer*>(fCurrentCommandBuffer.get());
    const DawnCommandBuffer::EncodingStats encodingStats = dawnCmdBuffer->encodingStats();
    dawnSharedContext()->recordInstrumentation(DawnInstrumentationEvent::kRenderPassEncoded,
                                               0,
                                               encodingStats.fRenderPasses);
    dawnSharedContext()->recordInstrumentation(DawnInstrumentationEvent::kRenderPassCommandEncoded,
                                               0,
                                               encodingStats.fRenderPassCommands);
    dawnSharedContext()->recordInstrumentation(DawnInstrumentationEvent::kDrawCommandEncoded,
                                               0,
                                               encodingStats.fDrawCommands);
    const bool timed = dawnSharedContext()->cpuTimingEnabled();
    const uint64_t finishStartMicros = timed ? DawnNowMicros() : 0;
    auto wgpuCmdBuffer = dawnCmdBuffer->finishEncoding();
    dawnSharedContext()->recordInstrumentation(
            DawnInstrumentationEvent::kCommandBufferFinished,
            timed ? DawnNowMicros() - finishStartMicros : 0);
    wgpu::CommandBuffer postSubmit = std::move(fPendingPostSubmit);
    if (!wgpuCmdBuffer) {
        fCurrentCommandBuffer->callFinishedProcs(/*success=*/false);
        return nullptr;
    }

    // how many submissions the GPU has not reported finished yet, sampled before this one joins
    // them. a queue that keeps growing is the signature of frame production outrunning the GPU.
    dawnSharedContext()->recordInstrumentation(
            DawnInstrumentationEvent::kSubmissionDepth,
            0,
            static_cast<uint64_t>(this->outstandingSubmissionCount()));

    const uint64_t submitStartMicros = timed ? DawnNowMicros() : 0;
    {
        peach_measure::Scope measure(peach_measure::kSubmit);
        if (postSubmit) {
            wgpu::CommandBuffer cmds[2] = {wgpuCmdBuffer, postSubmit};
            fQueue.Submit(/*commandCount=*/2, cmds);
        } else {
            fQueue.Submit(/*commandCount=*/1, &wgpuCmdBuffer);
        }
    }
    peach_measure::submitted();
    const uint64_t submitEndMicros = timed ? DawnNowMicros() : 0;
    dawnSharedContext()->recordInstrumentation(DawnInstrumentationEvent::kQueueSubmitted,
                                               submitEndMicros - submitStartMicros);

#if defined(__EMSCRIPTEN__)
    return std::make_unique<DawnWorkSubmissionWithAsyncWait>(
            std::move(fCurrentCommandBuffer), this, dawnSharedContext(), timed, submitEndMicros);
#else
    return std::make_unique<DawnWorkSubmissionWithFuture>(std::move(fCurrentCommandBuffer), this);
#endif
}

#if defined(GPU_TEST_UTILS)
void DawnQueueManager::startCapture() {
    // TODO: Dawn doesn't have capturing feature yet.
}

void DawnQueueManager::stopCapture() {
    // TODO: Dawn doesn't have capturing feature yet.
}
#endif

} // namespace skgpu::graphite
