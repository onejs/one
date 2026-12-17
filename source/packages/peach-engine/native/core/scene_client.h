#pragma once
#include "node_record_columns.h"
#include "peach_core.h"
#include "host_handle.h"
#include "services/service_value.h"
#include <functional>
#include <string>
#include <string_view>
#include <vector>

namespace peach_paint { struct PaintStyleFacts; }
namespace peach_scene_client {
// hot op 5's operations (core-abi/web/sceneClientContract.ts): the handler
// takes the operation and three numbers; abi, geometry and layout read four
// more from the hot buffer
enum class Operation {
  abi, migrate, replay, adopt, stamp, retire, apply, retained, yield, geometry, layout,
  transform, layoutMatrix, scrolled, reservedStickyHidden, readStyleWire, previousLayout,
  initializeWire, classicLayoutActive, reservedPaintInputs, mutateScroll,
  beginClientRelease, liveGeometryScope, liveGeometryPath, sharedTransitionBoundary,
  replayStyleClients, guestCallback, treeObservers, importedHandle, setDevice, rtlScroll
};
enum class PreviousLayout { status, read, clear, write, preserveBeforeAdopt, preserveSuppliedFrame };
bool moveInputCaretScroll(peach_node node, double x, double y);
bool sampleScrollPresentation(int slot, double fromX, double fromY, double progress);
void stampPaintKind(int slot, int kind);
enum class ScrollMutation { x, y, presentation, zoom, clearZoom, adoptX, adoptY };
int mutateGuestScroll(peach_node node, ScrollMutation mode, double value);
enum class LiveStyleRead { geometry, path, paint };
std::string_view nodeKindName(peach_node node);
int scrollRefusal(peach_node node);

class [[gnu::visibility("hidden")]] ScrollStepDamage {
 public:
  ScrollStepDamage(int rootSlot, int damageId);
  ~ScrollStepDamage();
  ScrollStepDamage(const ScrollStepDamage&) = delete;
  ScrollStepDamage& operator=(const ScrollStepDamage&) = delete;
  bool movedOffset() const { return moved_; }
  bool commit();
  static bool writeOffset(int slot, double x, double y);
  static bool ownsOffset(int slot);

 private:
  static thread_local ScrollStepDamage* active_;
  ScrollStepDamage* previous_ = nullptr;
  int rootSlot_, damageId_;
  int slot_ = -1;
  int batch_ = 0;
  double paint_ = 0;
  double bounds_ = 0;
  bool moved_ = false;
  bool invalid_ = false;
};
enum class SharedBoundary { read, remove, install };
enum class GuestCallback {
  nativeProps = 0,
  command = 1,
  scroll = 2,
  touch = 3,
  press = 4,
  gesture = 5,
  textLayout = 6,
  refresh = 7,
  layout = 8,
  scrollOffset = 9,
  hostMove = 10,
  hostChildrenChange = 11,
  valueListener = 12,
  animationEnd = 13,
  count = 14
};
int dispatchGuestCallback(int slot, GuestCallback family);
// adds (0), removes (1) or calls (2) a scroll offset listener of `client`;
// both handles are borrowed
void noteHostMoveObserver();
void refreshGeometryPath(peach_node node);
void refreshPaintStyle(int slot);
void bumpLayoutVersion(peach_node node);
void invalidateImportedLayout(peach_node node, bool children);
void translateAnimatedLayout(peach_node node, double x, double y);
void notifyHostChildrenChange(peach_node node);
void notifyListRowFlowChanged(peach_node parent);
void assignConnectedStyle(peach_node node, double owner, peach_handle style);
void assignNativePropsIfChanged(peach_node node, peach_handle props);
void setFabricDrawnByParent(peach_node node, bool drawnByParent);
void scrollImmediately(peach_node node, double y);
void publishTextLayout(peach_node node, bool accessibilityChanged = false);
void yieldFrame();
void requestControlFrame();
void retireSlot(int slot);
void acceptYogaFrame(peach_node node, bool changed);
void acceptLayoutWrite(peach_node node, int flags, bool changed);
void commitYogaLayout(double retainedArea);
void invalidateYogaBoundary(peach_node node, bool report);
enum AnimatedStyleCommit : unsigned {
  kAnimatedStyleReady = 2,
  kAnimatedStyleBeginMask = 3,
  kAnimatedStyleWritten = 4,
  kAnimatedStyleWasFlipped = 8,
  kCheckAnimatedStyleFlip = 1024,
  kAnimatedStyleHorizontal = 2048,
};
unsigned beginAnimatedStyle(peach_node node, unsigned effect);
bool finishAnimatedStyle(peach_node node, unsigned receipt);
// what a scrolled write restates from the node record
enum Scrolled { kScrollLane = 1, kZoomLane = 2, kScrollIndicator = 4, kScrollPaint = 8 };
int applyRecordEffect(peach_node node, peach_core_scene::RecordEffect effect, bool wasHidden);
void reportMutationStatus(int status);
const peach_paint::PaintStyleFacts* committedNodeStyle(int slot);
bool canReadNativeTransform(int slot);
uint32_t releaseClient(peach_node node);
int applyPropCommitEffect(peach_node node, int effect, int key, int value,
                          int style = 0, int flattened = 0, int beforeFlat = 0);
void applyStyleMutation(peach_node node, int target, int scope);
bool publishDrivenStyle(peach_node node, int phase, bool derived);
bool reportStackingInvalidation(int slot, int boundary, bool order);
uint32_t writeTextHostContent(peach_node node, const char16_t* value, unsigned units, bool fragment);
void publishTextContentChange(peach_node node);
int createTextFragment(peach_handle client, std::u16string_view text, double* receipt, int tag = 0);
int applyReactTopology(peach_node parent, peach_node child, peach_node before, int operation,
                       const std::function<void()>& detached, const double* textReceipt = nullptr);
// a removed child a layout animation held in the scene: released with its subtree when its exit ends
void releaseHeldExit(peach_node parent, peach_node child);
// `removed` borrows each released child's client
int clearReactChildren(peach_node parent, const std::function<void(peach_handle)>& removed);
int applyReactVisibility(peach_node node, bool hidden);
void beginReactNodeCommit();
int endReactNodeCommit();
#ifndef PEACH_GUEST
double markAnimatedStyleWire(peach_node target, bool paintChange, int lease);
#endif
#ifndef PEACH_GUEST
// the accessibility rows of the semantics the leaf at `slot` hosts, in the root's space
peach::services::Value hostedRows(int slot, bool ignorePresentationTransforms);
#endif
}
