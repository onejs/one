#import <Foundation/Foundation.h>
#import <QuartzCore/CAMediaTiming.h>
#include <stdint.h>
#include <atomic>
#include <memory>
#include "../../native/core/peach_core.h"

@class UIView, UIScrollView, UITableView, UIUpdateInfo, UIWindow, CADisplayLink;

enum class PeachDiagnosticKind : uint8_t {
  Frame = 1,
  DroppedFrames,
  Mount,
  ReactCommit,
  JavaScriptTask,
  JavaScriptError,
  Route,
  TransitionIn,
  TransitionOut,
  TransitionInEnd,
  TransitionOutEnd,
  MemoryMiB,
  MemoryWarning,
  Lifecycle,
  Keyboard,
  Rotation,
  Thermal,
  LowPower,
  Input,
  DisplayInterval,
  MainRunLoopBusy,
  NativeScrollPhase,
  TouchPhase,
  TouchDelivery,
  ScrollStep,
  ScrollCommitSlack,
  TableRangeRequest,
  TableWindowChange,
  TableKeysChange,
  ReactPass,
  ReactPassFlags,
  ReactRenderUs,
  ReactRenderYields,
  ReactUpdateAgeUs,
  ReactComponentBytes,
  ReactFrameIntervalUs,
  ReactFramePhaseUs,
  ReactMutationEnd,
  ReactMutationUs,
  ReactMountBatch,
  ReactPassEnd,
  ReactPassUs,
  MountBatch,
  // retired journal kinds keep their slots for older reports.
  ScrollPresentationTime,
  ScrollPresentationGap,
  ScrollPresentationLateUs,
  ScrollSweepConfiguration,
  ScrollSweepConfigurationEnd,
  ScrollSweepFrame,
  // main-thread time from the start of a moving scroll update through the end of its CA commit.
  ScrollCommitWorkUs,
};

enum class PeachDiagnosticTouchPhase : uint8_t {
  Down = 1,
  FirstMove,
  Up,
  Cancel,
};

enum class PeachStallPhase : uint8_t {
  Mount = 0,
  ReactCommit,
  JavaScriptTask,
  Markdown,
  Image,
  Layout,
  CSS,
  Text,
  CACommit,
  Table,
  Scroll,
  Input,
  Drawing,
  Count,
};

// idle means no finger down, no scroll dragging or decelerating, and no input for a second.
struct PeachInteractionState {
  bool idle;
  bool touching;
  bool scrolling;
  double sinceInputSec;  // negative before the first input
  double idleAt;
};

struct PeachDevStallStats {
  uint64_t turnsOver8ms;
  uint64_t turnsOver16ms;
  double maxTurnMs;
  double totalStallMs;
  double phaseMs[static_cast<size_t>(PeachStallPhase::Count)];
};

extern std::atomic_bool PeachDiagnosticsEnabled;
extern bool PeachWorkTrackingEnabled;
extern bool PeachDevStallEnabled;
extern bool PeachProfilerActive;
// true while the main thread is inside a named stall phase or the core animation commit.
extern std::atomic_bool PeachStallPhaseAttributed;
void PeachStartDiagnostics();

enum class PeachWorkKind : uint8_t { Commit, Mount, Layout, Tick, Shader, Count };
void PeachDiagnosticWork(PeachWorkKind kind, double endSec, double durationSec, const char* driver,
                         peach_node node = 0, const char* property = nullptr);
void PeachDiagnosticAnimation(bool begin);
struct PeachCapturedWork;
void PeachDiagnosticCaptureWork(double now);
std::shared_ptr<PeachCapturedWork> PeachDiagnosticTakeCapturedWork(double now, bool continueCapture);
NSArray* PeachDiagnosticDescribeCapturedWork(const PeachCapturedWork* captured);
NSString* PeachDiagnosticIdleOffender(double now);
void PeachDiagnosticEvent(PeachDiagnosticKind kind, uint32_t value = 0);
void PeachDiagnosticRoute(PeachDiagnosticKind kind, NSString* name);
void PeachDiagnosticFrame(double timestamp, double interval, double previous, double previousInterval);
void PeachDiagnosticTouch(PeachDiagnosticTouchPhase phase, double timestamp);
// a native scroll view's drag, momentum or scroll to top phase
void PeachDiagnosticScroll(peach_core* core, peach_node node, peach_scroll_phase phase);
// a finger or a native scroll view moved: keep watching frames
void PeachDiagnosticMotion();
// how far a native scroll view moved along its axis in one callback
void PeachDiagnosticScrollStep(UIView* view, double points);
bool PeachMeasurePresentationMarker(UIWindow* window, double milliseconds, void (^complete)(NSDictionary*));
bool PeachMarkDiagnosticMoment();
void PeachSetDiagnosticMetadata(NSDictionary* metadata);
void PeachSetDiagnosticsDestination(NSString* url, NSDictionary<NSString*, NSString*>* headers);
void PeachDevStallPushPhase(PeachStallPhase phase);
void PeachDevStallPopPhase(PeachStallPhase phase);
bool PeachDevStallGetStats(PeachDevStallStats* out);
void PeachDevStallResetStats();
void PeachDiagnosticsEnableProfilerHooks(bool enabled, bool continuousFrames);
NSString* PeachDiagnosticsExecutableUUID();
NSString* PeachDiagnosticsCurrentRoute();
// the current route without allocating; valid until the next route change on the main thread.
const char* PeachDiagnosticsCurrentRouteName();
PeachInteractionState PeachDiagnosticsInteraction(double now);
NSDictionary* PeachDiagnosticCommitJournal(double from, double until);
void PeachDiagnosticReactFramePhase(double now);
uint32_t PeachDiagnosticNextMountBatch();
void PeachDiagnosticNoteFrameDeadline(double targetSec, double intervalSec);
bool PeachDiagnosticFrameDeadline(double* targetSec, double* intervalSec);

class PeachStallPhaseScope {
 public:
  explicit PeachStallPhaseScope(PeachStallPhase phase)
    : phase_(phase), active_((PeachDevStallEnabled || PeachProfilerActive) ? 1 : 0) {
    if (active_) PeachDevStallPushPhase(phase_);
  }
  ~PeachStallPhaseScope() {
    if (active_) PeachDevStallPopPhase(phase_);
  }
 private:
  PeachStallPhase phase_;
  uint8_t active_;
};

class PeachDiagnosticSpan {
 public:
  explicit PeachDiagnosticSpan(PeachDiagnosticKind kind, double minimum = 0, uint32_t mountBatch = 0)
    : kind_(kind),
      minimum_(minimum),
      mountBatch_(mountBatch),
      start_((PeachDiagnosticsEnabled || (kind == PeachDiagnosticKind::Mount && PeachWorkTrackingEnabled))
        ? CACurrentMediaTime() : 0),
      stallPhase_(static_cast<uint8_t>(PeachStallPhase::Count)) {
    if (PeachDevStallEnabled || PeachProfilerActive) enterStallPhase();
  }
  void setMountDriver(const char* driver, peach_node node = 0, const char* property = nullptr) {
    driver_ = driver;
    node_ = node;
    property_ = property;
  }
  ~PeachDiagnosticSpan() {
    if (stallPhase_ < static_cast<uint8_t>(PeachStallPhase::Count))
      PeachDevStallPopPhase(static_cast<PeachStallPhase>(stallPhase_));
    if (start_) finishDiagnostic();
  }
 private:
  void enterStallPhase();
  void finishDiagnostic();
  const char* driver_ = nullptr;
  const char* property_ = nullptr;
  peach_node node_ = 0;
  PeachDiagnosticKind kind_;
  double minimum_;
  uint32_t mountBatch_;
  double start_;
  uint8_t stallPhase_;
};
