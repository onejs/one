#pragma once
#include <JavaScriptCore/JavaScript.h>
#include "../../native/core/peach_core.h"

typedef void (^PeachCommitContainer)(peach_node, const uint8_t*, size_t, size_t);
struct PeachCommitObservation {
  peach_node node = 0;
  const char* property = nullptr;
};

JSObjectRef peachCommitBufferGuard(JSContextRef context);

// a large commit whose rows javascript hands down while it is still writing
// them, decoded on a worker into the open transaction and committed there as
// detached subtrees. it is speculative: any other call from javascript settles
// it, releasing what it built, and the commit then decodes from its own buffers.
class PeachCommitStream;
PeachCommitStream* peachCommitStreamCreate(peach_core* core, peach_surface surface);
void peachCommitStreamDestroy(PeachCommitStream* stream);
// drops the open stream, if any; every javascript entry into the host calls it first
void peachCommitStreamSettle();

JSValueRef peachApplyCommit(JSContextRef context, peach_core* core, peach_surface surface,
                            size_t count, const JSValueRef* args, JSValueRef* exception,
                            JSObjectRef bufferGuard,
                            PeachCommitContainer configure = nullptr,
                            PeachCommitObservation* observation = nullptr,
                            PeachCommitStream* stream = nullptr);
