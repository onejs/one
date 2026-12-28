#ifndef PEACH_CORE_NODE_TABLE_H_
#define PEACH_CORE_NODE_TABLE_H_

// generational node handles and transactions over the scene table's lanes.
// the table owns the lane buffers the native scene, layout and paint code
// already read by slot, grows them on demand and republishes them. a
// commit stages topology for the slots its commands touch, validates the
// whole batch, then writes the lanes, so a failed commit changes nothing.

#include "peach_core.h"
#include "node_record.h"
#include "scene_snapshot.h"

#include <stddef.h>
#include <stdint.h>
#include <memory>
#include <unordered_map>
#include <utility>
#include <vector>

namespace peach_core_scene {

enum class State : uint8_t { free, speculative, live };

struct NodeRecordReadSlot {
  uint32_t generation = 0;
  const NodeRecord* record = nullptr;
};

struct Slot {
  uint32_t generation = 1;
  State state = State::free;
  peach_node_kind kind = PEACH_NODE_BOX;
  peach_surface surface = 0;
  std::unique_ptr<NodeRecord> record;
  std::unique_ptr<std::array<double, peach_scene::kLayoutMatrixStride>> layoutMatrix;
};

// how a commit reaches the rest of the core. `adopt` runs as a node turns
// live: at a live allocation, or for each speculative node a commit keeps
// before any `children` call names it;
// `children` passes a parent's complete new child order; `retire` runs before
// a slot's generation advances, after it has left every child order.
struct Hooks {
  void* user = nullptr;
  void (*buffers)(void* user, size_t capacity, int32_t* integers, double* doubles,
                  float* floats, const NodeRecordReadSlot* records) = nullptr;
  void (*adopt)(void* user, int slot) = nullptr;
  void (*adoptBatch)(void* user, const int32_t* slots, size_t count) = nullptr;
  void (*children)(void* user, int parent, const int32_t* children, size_t count) = nullptr;
  void (*retire)(void* user, int slot, bool live) = nullptr;
  void (*retireBatch)(void* user, bool begin, const int32_t* slots, size_t count) = nullptr;
  bool (*retireSlotsBulk)(void* user, const int32_t* slots, size_t count) = nullptr;
  bool (*allowsChildren)(void* user, int parent) = nullptr;
  void (*dropRecord)(void* user, peach_node node) = nullptr;
  void (*authoredChildren)(void* user, peach_node node) = nullptr;
  // the scene parent an insert under `parent` lands in, where a host view adopts its children
  int (*adoptedParent)(void* user, int parent, int child) = nullptr;
  void (*parentChanged)(void* user, peach_node node) = nullptr;
  void (*frameChanged)(void* user, peach_node node, uint32_t flags) = nullptr;
};

// a non-topology mutation, applied in order after the commit's topology
struct Payload {
  uint32_t type;
  peach_node node;
  uint32_t value;
  uint32_t offset, length;
  bool fromPacket = false;
};

struct PayloadStorage {
  std::vector<Payload> entries;
  std::vector<uint8_t> bytes;
};

class Table;
class SceneImports;
class ScenePublisher;

class Txn {
 public:
  Txn(Table& table, peach_surface surface, PayloadStorage storage = {})
      : table_(table), surface_(surface), payloads_(std::move(storage)) {}
  peach_surface surface() const { return surface_; }
  peach_status create(peach_node_kind kind, peach_node* out);
  // grows the table at most once for `count` creates
  void reserve(size_t count);
  void createFreshBatch(const uint8_t* kinds, size_t count, peach_node* outHandles);
  peach_status createGenerated(peach_node_kind kind, RecordFlags position, peach_node* out);
  peach_status insert(peach_node parent, peach_node child, peach_node before);
  peach_status remove(peach_node child);
  // the same with the sibling the child follows (PEACH_NODE_NONE for the
  // first), so a caller that knows it links in constant time
  peach_status insertAfter(peach_node parent, peach_node child, peach_node previous);
  peach_status removeAfter(peach_node child, peach_node previous);
  // a released node leaves its parent and orphans its children
  peach_status release(peach_node node);
  peach_status apply(const peach_command* commands, size_t count);
  peach_status payload(uint32_t type, peach_node node, uint32_t value, const void* bytes,
                       size_t length);
  bool onlyPayload(uint32_t type) const;
  bool onlyReleases(void* user, bool (*matches)(void*, peach_node)) const;
  // whether a command moves, removes or releases the node
  bool relinks(peach_node node) const;
  peach_status authoredPayload(peach_node node, int& slot);
  peach_status retainControllerRoot(peach_node node);
  // `root` is the surface's root slot after the commit, or -1. a created node
  // the root does not reach is released; on failure nothing changes and the
  // transaction stays open
  using Apply = void (*)(void* user, int slot, const Payload& payload, const uint8_t* bytes);
  peach_status commit(int root, Apply apply, void* user, bool requireAttachedCreates = false);
  // commits what is staged while every command names only nodes this
  // transaction created: they go live but detached, their payloads apply, and
  // payloads on other nodes stay staged. commit() later releases each such
  // subtree it leaves detached, and abandon() releases them all. false, with
  // nothing changed, when a command reaches another node
  bool commitDetached(Apply apply, void* user);
  void abandon();
  // the next transaction reuses it, but one stylesheet with fonts must not size it for good.
  PayloadStorage takePayloadStorage() {
    if (payloads_.bytes.capacity() > 256 * 1024) payloads_.bytes = std::vector<uint8_t>();
    return std::move(payloads_);
  }
  // the command a failed apply or commit stopped at, or the command count
  // when the batch failed as a whole
  size_t failedCommand() const { return failed_; }
  // a command's op, as the txn trace records it
  enum class Op : uint8_t { insert, insertAfter, remove, removeAfter, release, payload };

 private:
  friend class SceneImports;
  struct Command {
    Op op;
    peach_node node, parent, before;
  };
  peach_status resolve(peach_node node, int* slot) const;
  peach_status insertAfterVerified(peach_node parent, peach_node child, peach_node previous);
  peach_status stagePayload(uint32_t type, peach_node node, uint32_t value,
                            const void* bytes, size_t length, bool fromPacket);
  peach_status commitFreshTree(int root, const std::vector<uint32_t>& overrideStamp, uint32_t epoch,
                               const std::vector<std::pair<uint32_t, uint32_t>>& overrideSpan,
                               const std::vector<int32_t>& resolvedChildren,
                               const std::vector<int32_t>& freshParents, Apply apply,
                               void* user, size_t extraPayloads = 0,
                               bool skipChildrenHook = false,
                               bool skipAuthoredChildrenHook = false);
  peach_status stagePayloadVerified(uint32_t type, peach_node node, uint32_t value,
                                    const void* bytes, size_t length, bool fromPacket);
  peach_status commitStaged(int root, Apply apply, void* user, bool requireAttachedCreates,
                            bool detached);
  // records a staging refusal for a failed status and returns it
  peach_status refused(peach_status status, Op op, peach_node node, peach_node parent,
                       peach_node sibling) const;
  Table& table_;
  peach_surface surface_;
  std::vector<Command> commands_;
  PayloadStorage payloads_;
  const uint8_t* packet_ = nullptr;
  std::vector<int32_t> created_, controllerRoots_;
  // tops of the subtrees commitDetached made live, and which slots it made live
  std::vector<int32_t> detachedTops_;
  std::vector<bool> detachedLive_;
  size_t authoredPayloads_ = 0;
  size_t reserved_ = 0;
  size_t failed_ = 0;
};

struct TreeQuietReader {
  std::vector<peach_node> roots;
  double seenAt;
};

const ControllerAppearance* controllerAppearanceAt(int slot);

class Table {
 public:
  explicit Table(const Hooks& hooks);
  ~Table();
  Table(const Table&) = delete;
  Table& operator=(const Table&) = delete;

  // the live or speculative slot a handle names, or -1 for a stale handle
  [[gnu::always_inline]] inline int resolve(peach_node node) const {
    const uint32_t slot = static_cast<uint32_t>(node);
    if (slot >= slots_.size() || slots_[slot].state == State::free ||
        slots_[slot].generation != node >> 32)
      return -1;
    return static_cast<int>(slot);
  }
  [[gnu::always_inline]] inline peach_node handle(int slot) const {
    return (static_cast<uint64_t>(slots_[slot].generation) << 32) | static_cast<uint32_t>(slot);
  }
  const Slot& slot(int slot) const { return slots_[slot]; }
  size_t capacity() const { return slots_.size(); }
  const Slot* slotsData() const { return slots_.data(); }
  bool prepareFreeSlots(size_t count);
  // changes whenever a slot becomes live or retires
  uint64_t livenessRevision() const { return liveness_; }

  int32_t* integers(int slot) { return integers_.data() + slot * peach_scene::kI32Stride; }
  int32_t lastChild(int slot) const { return lastChild_[slot]; }
  int32_t previousSibling(int slot) const { return previousSiblings_[slot]; }
  double* doubles(int slot) { return doubles_.data() + slot * peach_scene::kF64Stride; }
  float* floats(int slot) { return floats_.data() + slot * peach_scene::kF32Stride; }
  double* layoutMatrix(int slot, bool create);
  // releases every slot a surface owns, live or speculative
  void releaseSurface(peach_surface surface);
  peach_status retireBulk(std::vector<int32_t> retireList, peach_surface surface,
                          bool* hadScrollSlots = nullptr);
  // peach_node_create: live from allocation, released by its owner's
  // transaction rather than by a commit's reachability
  int allocateLive(peach_node_kind kind, peach_surface surface);
  bool ensureFreeSlots(size_t count);
  void setScreenCard(peach_node node, bool presented);
  int coveringScreenCard(peach_node root);
  int32_t nextAuthoredTag() const;
  int32_t reserveAuthoredTag();
  void setAuthoredTagFloor(int32_t floor);
  int authoredSlot(int32_t tag) const;
  void nameAuthoredClient(peach_node node, int32_t tag);
  [[gnu::always_inline]] inline NodeRecord* record(peach_node node) {
    const int slot = resolve(node);
    return slot >= 0 ? slots_[slot].record.get() : nullptr;
  }
  int placeholderChild(int slot);
  void setKind(peach_node node, int kind);
  peach::scroll::ChromeState* scrollChrome(peach_node node, bool create);
  double recordValue(peach_node node, int column);
  std::array<double, 2> scrollContentBounds(peach_node node);
  std::array<double, 2> scrollContentExtent(peach_node node);
  peach_node lastViewChild(peach_node node);
  std::array<double, 2> scrollChildExtent(peach_node node);
  void visitRecords(void (*visit)(peach_node));
  void markWire(peach_node node, double revision, bool content, bool shape);
  class WireBatch {
   public:
    explicit WireBatch(Table& table);
    ~WireBatch();
    WireBatch(const WireBatch&) = delete;
    WireBatch& operator=(const WireBatch&) = delete;

   private:
    Table& table_;
  };
  double nextWireRevision();
  void markStyle(peach_node node);
  void markFrame(peach_node node, double epoch);
  void markFrameSlot(int slot, double epoch);
  void frameChanged(peach_node node);
  void markGuestProps(peach_node node) {
    if (auto* entry = record(node)) ++entry->guestPropsRevision;
  }
  void setParent(peach_node node, peach_node parent);
  std::vector<peach_node> orphanedNodes();
  double ancestorFrameRevision(peach_node node);
  bool within(peach_node node, peach_node ancestor);
  int editChildren(peach_node parent, peach_node child, peach_node before, int op);
  std::array<double, 12> clocks{0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0};
  double treeChangedAt = -INFINITY;
  uint64_t geometryEpoch = 0;
  uint32_t lastQuietReader = 0;
  std::unordered_map<uint32_t, TreeQuietReader> quietReaders;
  void snapshot(SnapshotWriter& out) const;
  void restore(SnapshotReader& in);
  void publish();
  SceneImports& imports();
  ScenePublisher& publisher();
  bool hasGeneratedRecords() const { return hasGeneratedRecords_; }

 private:
  friend class Txn;
  struct Stage {
    int32_t slot, parent, first, last, next, previous;
    bool live, changed;
    bool confirmedAttached = false;
  };
  int allocate(peach_node_kind kind, peach_surface surface);
  void retire(int slot, bool live, bool clearOverflowClip = true, bool dropRecord = true,
              bool notifyImports = true, bool notifyInputObserver = true);
  void grow(size_t needed);
  void resizeSlots(size_t count);
  size_t grownCapacity() const;
  void clearLanes(int slot);
  int stageIndex(int slot);
  Stage& stage(int slot);
  void detachChildren(int parentSlot);
  void detach(int slot);
  bool liveAfter(int slot);
  void resetStages();

  Hooks hooks_;
  std::unique_ptr<SceneImports> imports_;
  std::unique_ptr<ScenePublisher> publisher_;
  std::vector<Slot> slots_;
  std::vector<NodeRecordReadSlot> readSlots_;
  std::vector<peach_node> screenCards_;
  int32_t lastAuthoredTag_ = 0;
  std::unordered_map<int32_t, peach_node> authoredTags_;
  std::vector<int32_t> free_;
  std::vector<int32_t> integers_;
  std::vector<double> doubles_;
  std::vector<float> floats_;
  // each slot's committed parent, where staging starts: a client may write
  // the parent lane ahead of its commit
  std::vector<int32_t> parents_;
  std::vector<int32_t> previousSiblings_;
  std::vector<int32_t> lastChild_;
  std::vector<int32_t> stageOf_;
  std::vector<Stage> stages_;
  std::vector<int32_t> order_;
  std::vector<int32_t> visitScratch_;
  std::vector<peach_node> childrenScratch_;
  std::vector<NodeRecord*> recordPool_;
  uint64_t liveness_ = 0;
  uint8_t growthStep_ = 0;
  uint32_t wireBatchDepth_ = 0;
  double wireBatchRevision_ = 0;
  double styleEpochClock_ = 0;
  double styleBatchEpoch_ = 0;
  bool hasGeneratedRecords_ = false;
};

}  // namespace peach_core_scene

#endif
