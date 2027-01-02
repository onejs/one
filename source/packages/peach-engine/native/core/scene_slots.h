#pragma once
#include "scene_text.h"
#include "node_table.h"
#include "host_handle.h"
#include <functional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace peach_paint { struct PaintStyleFacts; }
namespace peach_uikit {
bool hasProcessScenes();
bool isSelfFramedNode(peach_node node);
bool sharesAction(peach_node node, peach_node target);
}

extern "C" int peach_node_children_edit(peach_node parent, peach_node child, peach_node before, int op);
extern "C" void peach_node_record_parent(peach_node node, peach_node parent);

namespace peach_core_scene {
#if defined(__EMSCRIPTEN__) && !defined(PEACH_GUEST)
// the stream a slot's scene arrives on, 0 for a local one
uint32_t remoteReceiver(int slot);
const std::string* remoteImageScope(int slot);
void drainRemoteLiveTextures(double intervalMs);
#endif
// the engine's one surface over the table
inline constexpr peach_surface kSceneSurface = 1;
peach_core* sceneCore();
Table& sceneSlots();
// how far commits that draw nothing moved the wire clock, clocks[2]
inline double coveredWire = 0;
// whether the scene drew something since a producer's host last looked. a uikit commit advances the
// wire clock without advancing yoga layout or react commits, so its root publishes from this
inline bool drewSince(double& seen) {
  const double wire = sceneSlots().clocks[2] - coveredWire;
  return std::exchange(seen, wire) != wire;
}
// resolves an imported node's style into its lanes as a style import does, with `opacity` in
// place of the imported opacity when it is finite
void resolveImportedStyle(int slot, double opacity, double shadowOpacity = NAN);
// the opacity an imported node's last import sent, nan when it has none
double importedOpacity(int slot);
// what the last producer publish sent beside its packet; valid until the next publish
struct PublishedScene {
  std::span<const int32_t> removed;
  std::span<const uint32_t> changed, changedMeta;
  uint64_t sequence = 0;
};
const PublishedScene& lastPublishedScene();
// a host-created node that stands for the device: the root its scene's chains end at
void markSceneRoot(peach_node node);
// the client typescript attached to `node`, borrowed; 0 when it shows none
peach_handle sceneGuestClient(peach_node node, bool element);
// a node whose client is `reference`, a weak handle the scene now owns
peach_node createSceneGuest(int flags, int textRole, peach_handle reference, int tag = 0);
peach_status sceneTransactionStatus();
struct ChildMove { peach_node child, before; };
int commitChildOrder(peach_node parent, std::span<const ChildMove> moves);
std::u16string guestText(int slot);
std::u16string guestTextContent(int slot, bool inspect);
uint32_t writeGuestText(int slot, std::u16string_view text);
peach_handle authoredSceneClient(double tag, bool liveOnly);
uint32_t stageStyleFamily(int slot, const peach_style_entry* entries, unsigned bytes, unsigned header);
unsigned styleFamiliesToSample(int slot, unsigned families);
peach_status stageLayoutPlacement(peach_node node, const HookPlacement& placement);
// takes a node out of layout at its last published frame, or hands its place back
peach_status stageRetainedFrame(peach_txn*, peach_node, bool retained);
peach_status stageControllerLayout(peach_txn*, peach_node, const peach_layout_style::Authored*);
peach_status stageControllerPaint(peach_txn*, peach_node, const peach_paint::PaintStyleFacts*);
peach_status stageControllerAccessibility(peach_txn*, peach_node, std::span<const uint8_t>,
                                          bool allowUIKitActions = false);
peach_status stageInteractiveGlass(peach_txn*, peach_node, bool interactive,
                                   std::span<const double> fields, double littleGlowOpacity, bool unmasked = false);
peach_status stageControllerGlass(peach_txn*, peach_node, std::span<const double>);
// the program a glass node draws at its present size with this controller record, the node's own
// record left as it is
std::vector<double> controllerGlassProgram(int slot, std::span<const double> glass);
peach_status stageControllerVector(peach_txn*, peach_node, std::span<const uint8_t>);
peach_status stageControllerImage(peach_txn*, peach_node, std::span<const uint8_t>);
bool setLiveImage(peach_node node, std::string_view uri);
peach_status stageControllerLease(peach_txn*, peach_node, const void* controller, bool retain);
bool controllerLeaseHandedOff(const peach_txn*, peach_node, const void* controller);
struct ControllerAction {
  // move marks a contact that exceeded hold slop. a handled release prevents a tap.
  using Contact = bool (*)(void*, uint32_t key, uint32_t action, peach_pointer_phase, double time);
  void* owner = nullptr;
  void (*deliver)(void*, uint32_t key, uint32_t action) = nullptr;
  uint32_t key = 0, action = 0;
  Contact contact = nullptr;
};
peach_status beginControllerSurface(peach_core*, peach_surface, peach_txn**);
peach_status retainControllerRoot(peach_txn*, peach_node);
peach_status onControllerCommit(peach_txn*, std::function<void()> publish);
peach_status createControllerNode(peach_txn*, peach_node_kind, peach_node*,
    bool useArrivingFramesOnRotation = false);
peach_status stageControllerAction(peach_txn*, peach_node, ControllerAction);
bool isControllerNode(peach_node);
bool hasControllerAction(peach_node, const void* owner = nullptr);
bool activateController(peach_node);
bool controllerContact(peach_surface, int hit, uint32_t pointer, peach_pointer_phase, double time);
// the node's opacity lane, and a controller's write of it with the style's other lanes kept
double readControllerOpacity(peach_node);
// the node's children in order
std::vector<peach_node> controllerChildren(peach_node);
void writeControllerOpacity(peach_node, double opacity);
void writeControllerForegroundWhiteMix(peach_node, float amount);
bool readPresentedBounds(peach_node node, double* rect);
bool readRestingBounds(peach_node node, double* rect);
bool presentedBoundsContain(peach_node node, double x, double y, bool inclusive);

// what peach_core_drain_events hands the client next, oldest first
std::vector<peach_event>& sceneEvents();
// the device peach_surface_set_device last gave the surface
const peach_device& sceneDevice();
peach_status setSceneDevice(const peach_device& device);
// whether `core` is the engine's one core over this table
bool isSceneCore(const peach_core* core);
// advances whenever a committed change relinks any node's children or releases a slot
uint64_t topologyRevision();
uint64_t insetContainerRevision();
void setInsetOwningContainer(peach_node node, bool owns);
// advances whenever a node's visibility (opacity 0 <-> >0), z-index, clip,
// display-contents, glass presence, or over-app portal changes
uint64_t promotionStateRevision();
void notePromotionStyleChange(double prevOpacity, double nextOpacity,
                              double prevZ, double nextZ,
                              int prevFlags, int nextFlags);
uint64_t sceneBindingEpoch();

// shared guest scope operations for One surfaces over the shipping scene table
uint32_t openOneGuestScope();
void closeOneGuestScope(uint32_t scope, peach_surface surface);
peach_status beginOneGuestTxn(uint32_t scope, peach_core* ownerCore, peach_txn** out);
// `publications` receives what onControllerCommit queued, for the caller to run once its
// surface has closed the transaction
peach_status commitOneGuestTxn(peach_txn* txn, int rootSlot,
                               std::vector<std::function<void()>>& publications);
void abandonOneGuestTxn(peach_txn* txn);
void applyGuestText(int slot, peach_node node, const uint8_t* bytes, size_t len);
std::string_view guestUtf8(int slot);
}
