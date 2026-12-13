#import <Foundation/Foundation.h>
#import <JavaScriptCore/JavaScript.h>
#include "PeachDiagnostics.h"
#include "../../native/core/peach_core.h"

void PeachProfilerInit(void);
void PeachProfilerSetForeground(bool active, double now);
// timeOriginMs: the display clock time at which the runtime's performance.now() reads 0
void PeachProfilerAttachRuntime(JSGlobalContextRef context, peach_core* core, double timeOriginMs);
void PeachProfilerDetachRuntime(JSGlobalContextRef context, peach_core* core);
BOOL PeachProfilerHandleURL(NSURL* url);

BOOL PeachProfilerStart(NSDictionary* options);
NSDictionary* PeachProfilerStop(NSDictionary* options);
NSDictionary* PeachProfilerSnapshot(BOOL includeReact = NO, BOOL windowGeometry = NO);
BOOL PeachProfilerTakeTelemetrySnapshot(void (^complete)(NSString*));
BOOL PeachProfilerIsActive(void);
BOOL PeachProfilerIsRecordingCapture(void);

BOOL PeachProfilerIsOverlayVisible(void);
void PeachProfilerSetOverlayVisible(BOOL visible, NSDictionary* options);
void PeachProfilerSetOverlayHandler(void (^handler)(BOOL visible, NSDictionary* options));

void PeachProfilerRecordSpan(PeachStallPhase phase, double startSec, double durationSec);
void PeachProfilerRecordHostFrame(double startSec, double endSec);
void PeachProfilerRecordFrame(double timestampSec, double intervalSec, double deltaSec, uint32_t dropped);
void PeachProfilerRecordTurn(double startSec, double durationSec, const double* phaseSeconds,
                             size_t phaseCount, double caCommitSec);
void PeachProfilerRecordOverlaySelfTime(double durationSec);
// the main run loop entered (true) or finished (false) a turn, including its core animation commit
void PeachProfilerMainBusy(bool busy);
// names a suspended thread's backtrace leaf first, on any thread
NSArray* PeachProfilerDescribeStack(const uintptr_t* pcs, uint32_t depth);
// counts a finished React commit toward the render storm budget.
void PeachProfilerRecordReactCommit(void);
void PeachProfilerRecordInteractionTime(double now);
void PeachProfilerUpdateTopOffender(NSString* label);

// interaction spans (specs/one/profiler.md); call only while PeachProfilerActive
enum class PeachInteractionKind : uint8_t { Scroll, Navigate, Tap, Type, Sheet, Idle };
void PeachProfilerScroll(peach_core* core, peach_node node, peach_scroll_phase phase);
// a tap released or an edit landed on node
void PeachProfilerInput(PeachInteractionKind kind, peach_core* core, peach_node node);
// called before PeachDiagnosticRoute applies the route
void PeachProfilerRoute(PeachDiagnosticKind kind, NSString* route);
// a sheet's presentation changed, from its props or from UIKit
void PeachProfilerSheet(peach_node node);
