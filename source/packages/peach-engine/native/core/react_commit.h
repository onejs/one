#ifndef PEACH_CORE_REACT_COMMIT_H_
#define PEACH_CORE_REACT_COMMIT_H_

#include "peach_core.h"
#include "node_input_records.h"
#include "services/service_value.h"
#include "../paint/paint_values.h"

#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace peach_commit {

// Value-complete typed commit record opcodes flushed in one peach_react_commit() call
// during React's resetAfterCommit (no JS object pool IDs, no legacy host upcalls).
enum CommitOp : uint32_t {
  kOpCreateView = 1,       // [op, words, tempId, kind, flags, propsValue...]
  kOpCreateText = 2,       // [op, words, tempId, textUnits, packedUtf16...]
  kOpUpdateProps = 3,      // [op, words, slotOrTemp, gen, flags, propsValue...]
  kOpAppendChild = 4,      // [op, words, parentSlotOrTemp, parentGen, childSlotOrTemp, childGen]
  kOpInsertBefore = 5,     // [op, words, parentSlotOrTemp, parentGen, childSlotOrTemp, childGen, beforeSlotOrTemp, beforeGen]
  kOpRemoveChild = 6,      // [op, words, parentSlotOrTemp, parentGen, childSlotOrTemp, childGen]
  kOpClearChildren = 7,    // [op, words, parentSlotOrTemp, parentGen]
  kOpSetVisibility = 8,    // [op, words, slotOrTemp, gen, hidden]
  kOpWriteText = 9,        // [op, words, slotOrTemp, gen, isFragment, textUnits, packedUtf16...]
  kOpReleaseNode = 10,     // [op, words, slotOrTemp, gen, subtree]
  kOpSetNativeProps = 11,  // [op, words, slotOrTemp, gen, NativePropsMode, propsValue...]
  kOpConnectStyle = 12,    // [op, words, slotOrTemp, gen, ownerId, styleValue...]
  kOpDisconnectStyle = 13, // [op, words, slotOrTemp, gen, ownerId]
  kOpRegisterRoot = 14,    // [op, words, tempId, flags]
  kOpSetRecordField = 15,  // [op, words, slotOrTemp, gen, column, kind, a, b, c, d]
  kOpAnimatedStyle = 16,   // [op, words, slotOrTemp, gen, styleId, styleValue...]
  kOpLayoutAnimationConfig = 17,  // [op, words, 19 config words] (layout_animation_configs.h)
  kOpEncodedBatch = 18,    // [op, words, valueAddress] (value_codec.h encoded op array)
};

enum NativePropsMode {
  kImperativeProps = 0,
  kAnimatedNativeProps = 1,
  kAnimatedFabricProps = 2,
};

// CreateView / UpdateProps flags
enum CommitFlags : uint32_t {
  kFlagPortalView = 1u << 0,
  kFlagPaperRenderer = 1u << 2,
  kFlagFabricTextEpsilon = 1u << 3,
  kFlagSvgColorUsesPaintOpacity = 1u << 4,
  kFlagAndroidLinearText = 1u << 5,
  kFlagSharedBoundary = 1u << 6,
  kFlagInitialStacking = 1u << 7,
  kFlagHandleOnly = 1u << 8,
  kFlagShellOverlay = 1u << 9,
  kFlagControlKindShift = 16,
  kFlagControlKindMask = 0xffu << 16,
};

// Direct native control host kinds packed into CommitFlags bits 16..23 on kOpCreateView
enum HostControlKind : uint8_t {
  kControlNone = 0,
  kControlActivityIndicator = 1,
  kControlProgressBar = 2,
  kControlSwitch = 3,
  kControlSlider = 4,
  kControlSegmented = 5,
  kControlTextInputSingleline = 6,
  kControlTextInputMultiline = 7,
  kControlTabBar = 8,
  kControlPicker = 9,
  kControlDatePicker = 10,
  kControlColorPicker = 11,
  kControlModal = 12,
  kControlStatusBar = 13,
  kControlHudToast = 15,
  kControlSheetOverlay = 16,
  kControlSafeAreaProvider = 17,
  kControlRefresh = 18,
};

// Inline value-complete wire tags inside commit records
enum ValueTag : uint8_t {
  kValUndefined = 0,
  kValNull = 1,
  kValBoolFalse = 2,
  kValBoolTrue = 3,
  kValNumber = 4,          // [tag, double]
  kValString = 5,          // [tag, utf16Units, packedUtf16...]
  kValInternedKey = 6,     // [tag, keyId (1..kInternedKeyCount)]
  kValArray = 7,           // [tag, count, element0, ...]
  kValObject = 8,          // [tag, fieldCount, (keyValue, valValue)...]
  kValAnimatedHandle = 9,  // [tag, handleId, currentValue, flags]
  kValHandlerId = 10,      // [tag, handlerId]
  kValDynamicColor = 11,   // [tag, lightVal, darkVal, hcLightVal, hcDarkVal]
  kValPlatformColor = 12,  // [tag, platform (0=ios,1=android), count, name0...]
  kValSrgbColor = 13,      // [tag, r, g, b, a]
  kValStyleLayer = 14,     // [tag, styleId, fieldCount, (keyValue, valValue)...]
};

// Flags on kValAnimatedHandle
enum AnimatedHandleFlags : uint32_t {
  kAnimHasValue = 1u << 0,
  kAnimColor = 1u << 1,
  kAnimDrivenStyle = 1u << 2,
  kAnimHasDeps = 1u << 3,
};

struct CommitField;

struct CommitValueExtra {
  std::array<double, 4> srgb{0.0, 0.0, 0.0, 1.0};
  std::vector<uint32_t> depIds;
};

int stageScratchTextStyle(const double* records, uint32_t words);

struct CommitValue {
  using Field = CommitField;
  ValueTag tag = kValUndefined;
  uint8_t flags = 0;
  uint32_t id = 0;
  double number = 0.0;
  std::u16string text;
  std::vector<CommitValue> elements;
  std::vector<CommitField> fields;
  std::unique_ptr<CommitValueExtra> extra;

  CommitValue();
  ~CommitValue();
  CommitValue(const CommitValue&);
  CommitValue& operator=(const CommitValue&);
  CommitValue(CommitValue&&) noexcept;
  CommitValue& operator=(CommitValue&&) noexcept;

  const double* srgbData() const {
    static constexpr double kDefault[4]{0.0, 0.0, 0.0, 1.0};
    return extra ? extra->srgb.data() : kDefault;
  }
  double* ensureSrgb() {
    if (!extra) extra = std::make_unique<CommitValueExtra>();
    return extra->srgb.data();
  }
  const std::vector<uint32_t>& depIdsRef() const {
    static const std::vector<uint32_t> kEmpty;
    return extra ? extra->depIds : kEmpty;
  }
  std::vector<uint32_t>& ensureDepIds() {
    if (!extra) extra = std::make_unique<CommitValueExtra>();
    return extra->depIds;
  }

  static CommitValue makeUndefined() { return {}; }
  static CommitValue makeNull() { CommitValue v; v.tag = kValNull; return v; }
  static CommitValue makeBool(bool b) { CommitValue v; v.tag = b ? kValBoolTrue : kValBoolFalse; v.number = b ? 1.0 : 0.0; return v; }
  static CommitValue makeNumber(double n) { CommitValue v; v.tag = kValNumber; v.number = n; return v; }
  static CommitValue makeString(std::u16string s) { CommitValue v; v.tag = kValString; v.text = std::move(s); return v; }
  static CommitValue makeStringUtf8(std::string_view s);
  static CommitValue makeObject() { CommitValue v; v.tag = kValObject; return v; }
  static CommitValue makeArray() { CommitValue v; v.tag = kValArray; return v; }

  bool defined() const { return tag != kValUndefined; }
  bool isNull() const { return tag == kValNull; }
  bool nullish() const { return tag == kValUndefined || tag == kValNull; }
  bool isBool() const { return tag == kValBoolFalse || tag == kValBoolTrue; }
  bool isTrue() const { return tag == kValBoolTrue; }
  bool isFalse() const { return tag == kValBoolFalse; }
  bool isNumber() const { return tag == kValNumber; }
  bool isString() const { return tag == kValString || tag == kValInternedKey; }
  bool isFunction() const { return tag == kValHandlerId; }
  bool isArray() const { return tag == kValArray; }
  bool isObject() const { return tag == kValObject; }
  bool isAnimated() const { return tag == kValAnimatedHandle; }
  bool truthy() const;

  const CommitValue* find(uint32_t fieldHash) const;
  const CommitValue* find(std::string_view keyName) const;
  CommitValue* findMutable(uint32_t fieldHash);
  void setField(std::u16string key, uint32_t fieldHash, uint32_t internedKey, CommitValue value);
  void setField(std::string_view keyName, CommitValue value);
  void eraseField(uint32_t fieldHash);
  std::string utf8() const;
  peach::services::Value serviceValue(unsigned depth = 0) const;
  double numericValue() const;
  peach_paint::PaintValue toPaintValue(int slot = -1, unsigned depth = 0) const;
};

struct CommitField {
  std::u16string ownedKey;
  uint32_t fieldHash = 0;
  uint32_t internedKey = 0;
  CommitValue value;

  std::u16string_view keyView() const;
  std::string keyUtf8() const;
};

inline CommitValue::CommitValue() = default;
inline CommitValue::~CommitValue() = default;
inline CommitValue::CommitValue(CommitValue&&) noexcept = default;
inline CommitValue& CommitValue::operator=(CommitValue&&) noexcept = default;

bool commitValuesEqual(const CommitValue& a, const CommitValue& b);
bool commitValuesStrictEqual(const CommitValue& a, const CommitValue& b);

struct AuthoredNodeState {
  CommitValue props;
  CommitValue reactProps;
  CommitValue rawStyle;
  CommitValue drivenStyle;
  std::unordered_map<uint32_t, CommitField> fabricOverrides;
  struct ConnectedLayer {
    double owner = 0.0;
    CommitValue style;
    std::vector<uint32_t> ownedHandlerIds;
  };
  std::vector<ConnectedLayer> connectedStyles;
  std::vector<CommitValue> imperativeStyles;
  struct AnimatedBaseline {
    uint32_t fieldHash = 0;
    CommitValue value;
  };
  std::vector<AnimatedBaseline> animatedBaselines;
  // Event callback handler IDs keyed by FNV-1a prop field hash
  std::unordered_map<uint32_t, uint32_t> handlers;
  // Every kValHandlerId retained by this node's props (exact 1:1 refcount balance with TS)
  std::vector<uint32_t> ownedHandlerIds;
  // Style field hashes driven by animated values or connected animated layers
  std::unordered_set<uint32_t> animatedFieldHashes;
  // Shell surface ownership: 0 = other/shell, 1 = home, 2 = shell-overlay
  uint8_t surfaceKind = 0;
  uint8_t hostControlKind = 0;
  // a refresh view and the scroll view it is attached to name each other
  peach_node refreshPeer = PEACH_NODE_NONE;
  bool hasAnimatedStyle = false;
  bool hasSeparateReactProps = false;
  uint32_t styleId = 0;
  uint64_t rootCommitRevision = 0;
  // the commit that put this node under its parent
  uint64_t attachedInCommit = 0;
  std::vector<uint32_t> ownedStyleIds;

  const CommitValue& authoredReactProps() const {
    return hasSeparateReactProps ? reactProps : props;
  }
};

struct CommitReceipt {
  int status = 0;
  struct Created {
    uint32_t tempId = 0;
    uint32_t slot = 0;
    uint32_t generation = 0;
    int32_t tag = 0;
  };
  struct Retired {
    uint32_t slot = 0;
    uint32_t generation = 0;
    int32_t tag = 0;
  };
  struct PostCommitEvent {
    uint32_t kind = 0;
    uint32_t slot = 0;
    uint32_t generation = 0;
    uint32_t handlerId = 0;
    // fixed-width doubles for scroll events, value codec for other arguments
    std::vector<uint8_t> argument;
  };
  std::vector<Created> created;
  std::vector<Retired> retired;
  std::vector<uint32_t> freedHandlers;
  std::vector<PostCommitEvent> events;
  double lastAnimatedTag = 0.0;
  std::vector<double> packed;

  void clear();
  void pack();
};

// Interned key lookup shared with TS writer and rn_style_normalize.cpp
uint32_t internedKeyCount();
std::string_view internedKeyName(uint32_t id);
std::u16string_view internedKeyUtf16(uint32_t id);
uint32_t internedKeyHash(uint32_t id);
uint32_t internedKeyId(std::string_view name);
std::string_view lookupCustomStyleKeyName(uint32_t fieldHash);
uint32_t fieldHashOf(std::u16string_view text);
uint32_t fieldHashOf(std::string_view text);

// a value in the commit record words (ValueTag), as a react commit decodes it
void encodeCommitValue(const CommitValue& value, std::vector<double>& out);
bool decodeCommitValue(const double* words, size_t count, CommitValue& out);
// a value the page wrote with writeNativeValue (native-value.ts)
CommitValue decodeNativeValue(const uint8_t* encoded);

// Main commit & node state API
int commitBatch(const double* records, uint32_t words);
const CommitReceipt& lastReceipt();
AuthoredNodeState* nodeState(int slot);
const AuthoredNodeState* nodeStateConst(int slot);
void setFabricMaskSlot(peach_node node, bool mask);
peach::services::Value readScenePaintProps(int slot);
bool isListRow(int slot);
void retireNodeState(int slot);
// appends each `live:<channel>` the slot's committed source prop names as
// [length, utf-16 units...] and returns how many
int appendLiveSources(int slot, std::vector<uint32_t>& out);
void clearAllNodeStates();

// Pure C++ replacements for every legacy node/style host callback
double stackingQuery(peach_node node, int kind);
int sharedBoundaryActive(peach_node node);
void syncNodeStyle(peach_node node, int slot, bool initial);
bool replayAllNodeStyles();
bool publishDrivenNodeStyle(peach_node node, int phase, bool derived);
void noteAnimatedScalarChange(uint32_t identity);
void flushAnimatedScalarStyles();
void refreshLiveNodeStyle(int slot);
void applyNativeProps(peach_node node, const CommitValue& patch, bool animated);
bool applyConnectedStyle(peach_node node, double owner, const CommitValue& style, bool paintOnly = false);
CommitValue serviceValueToCommitValue(peach::services::Value& value, bool styleLayer = false, unsigned depth = 0);
void setNodeRawStyle(int slot, CommitValue style);
void patchNodeRawStyleField(int slot, std::u16string_view key, uint32_t fieldHash,
                            CommitValue value, bool markAnimated);
int applyPackedAnimatedStylePatch(int slot, const CommitValue& patch);
int lookupMirrorSurfaceSlot(uint16_t surfaceKind, int32_t viewTag);
void invalidateAnimSlotBoundary(int slot);
void recordNodeError(int status, std::string message);
const std::string& lastNodeError();
int lastNodeStatus();
void clearNodeError();
uint32_t handlerIdFor(int slot, uint32_t fieldHash);
void queuePostCommitEvent(uint32_t kind, int slot, uint32_t handlerId,
                          const peach_service_value* argument = nullptr);
bool queueScrollEvent(const peach_event& event, std::string_view prop);
// calls the javascript function held under handlerId, owned by no node
void queueHandlerEvent(uint32_t handlerId, const peach_service_value* argument = nullptr);
bool hasPendingEvents();
uint64_t eventDrainEpoch();
void callNodeHandler(peach_node node, std::string_view prop, const peach_service_value& argument);
bool isViewNode(peach_node node);
double scrollPresentationDisplacement(int slot);
peach_node resolveStyleOwnerNode(uint32_t styleId);
bool resolveCommitNodeInfo(int mode, int32_t key, uint32_t gen, double out[5]);
bool slotHasJsWrapper(int slot);
void markSlotHasJsWrapper(int slot);

// Direct conversion from legacy peach_node_wire::NodeInputRecords (for compat during cutover)
CommitValue valueFromWireRecord(const peach_node_wire::NodeInputRecords& records, int id,
                                unsigned depth = 0);

// Moved from node_style_input.cpp (zero PEACH_LEGACY_HOST_IMPORT)
int runNodeCommitPacket(double* commands, size_t count);
void runNodeStylePacket(const double* packet);

inline constexpr uint32_t kAnimTickNeedsLocalRender = 1u;
inline constexpr uint32_t kAnimTickHasBatch = 2u;

}  // namespace peach_commit

extern "C" {
double* peach_react_commit_reserve(uint32_t words);
int peach_react_commit(const double* records, uint32_t words);
const double* peach_react_commit_receipt();
uint32_t peach_react_handler_id(int slot, uint32_t fieldHash);
int peach_react_node_kind(const char* name, uint32_t length);
const char* peach_react_key_names(uint32_t* length);
const int32_t* peach_react_drive_tags(uint32_t identity, int mask, uint32_t* outCount);
const uint32_t* peach_react_node_drive_inputs(int slot, uint32_t* outCount);
int peach_react_animated_layer_owns_key(int slot, uint32_t fieldHash);
const uint8_t* peach_react_read_style_value(int slot);
int peach_react_install_style(int slot, const double* records, uint32_t words);
int peach_react_commit_driven_style(int slot);
double* peach_react_driven_batch_input(uint32_t capacity);
const uint8_t* peach_react_commit_driven_batch(const double* entries, uint32_t count);
void peach_react_set_surface_root(int slot, int surfaceKind);
uint32_t peach_react_anim_tick_step(const uint32_t* identities, uint32_t count);
int peach_react_anim_tick_consume_local();
void peach_react_bind_anim_ring_writer(
    uintptr_t reserveFn, uintptr_t writeFn, uintptr_t publishFn, uintptr_t wakeFn,
    uintptr_t readReleasedFn, uintptr_t parkSpaceFn, uint32_t ringCapacity);
void peach_react_bind_anim_ring_reader(
    uintptr_t nextFn, uintptr_t startFn, uintptr_t pullFn, uintptr_t ackFn, uintptr_t discardFn,
    uintptr_t shellNextFn, uintptr_t shellStartFn, uintptr_t shellDiscardFn, uintptr_t shellAckFn);
void peach_react_set_mirror_surface_tag(int surfaceKind, int32_t viewTag, int slot);
using PeachAnimRingSlotFn = void (*)(void* ctx, int slot, uint16_t surfaceKind, int layoutChanged);
int peach_react_drain_anim_ring(PeachAnimRingSlotFn onSlot, void* ctx);
int peach_react_anim_ring_has_pending();
int peach_react_anim_ring_flush_pending();
double peach_react_drive_revision();
const int32_t* peach_react_graph_consumers_batch(const uint32_t* identities, uint32_t count, uint32_t* outWords);
const double* peach_react_drain_events(uint32_t* outCount);
const char* peach_react_last_error();
// the live scene node React committed for an authored tag (a registered root's
// tag included), or 0. the handle carries its generation, so it fails to
// resolve once that node retires
peach_node peach_react_node_for_tag(int32_t tag);
uint64_t peach_react_root_commit_revision(peach_node root);
// drains the deduplicated root tags whose subtree any commit changed since the
// last take; the app producer takes once per frame and publishes each
// (core/scene_producer.h). valid until the next take or scene reset
const int32_t* peach_react_take_committed_roots(uint32_t* outCount);
// marks the root above `node` changed outside a commit, so the app producer
// publishes it next frame
void peach_react_mark_root_changed(peach_node node);
}

#endif  // PEACH_CORE_REACT_COMMIT_H_
