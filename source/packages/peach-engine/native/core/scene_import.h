#ifndef PEACH_CORE_SCENE_IMPORT_H_
#define PEACH_CORE_SCENE_IMPORT_H_

#include "node_table.h"
#include "peach_core_scene.h"
#include <algorithm>
#include <map>
#include <optional>
#include <string_view>
#include <unordered_map>
#include <utility>

namespace peach_core_scene {

struct ImportedInputPropsObserver {
  void (*commit)(peach_node, std::string_view) = nullptr;
  void (*retire)(peach_node) = nullptr;
  bool (*hasAny)() = nullptr;
  bool (*wantsProps)(std::string_view) = nullptr;
};

inline ImportedInputPropsObserver importedInputPropsObserver;
inline void (*importedSceneCommittedObserver)() = nullptr;

bool validSvgPicture(const uint8_t* bytes, size_t length);
size_t validGuestViewSize(const uint8_t* bytes, size_t length);

struct ImportedRecord {
  const uint8_t* bytes;
  uint32_t length;
  uint32_t nodeIndex;
  int32_t hint = 0;
  uint16_t type = 0;
  uint8_t unchanged : 1 = 0;
  uint8_t positionOnly : 1 = 0;
  uint8_t layerMotionOnly : 1 = 0;
  uint8_t awaitingPixels : 1 = 0;
  uint8_t samePaintProps : 2 = 0;  // 0 unknown, 1 different, 2 identical
};

class SceneImports {
 public:
  explicit SceneImports(Table& table) : table_(table) {}
  static constexpr int32_t kValidateInvalid = -1;
  static constexpr int32_t kValidateSkip = -2;
  static constexpr int32_t kPaintPropsRevisionsOnly = -3;
  static constexpr int32_t kLanesClipModeOnly = -4;
  using Validate = int32_t (*)(void* user, uint32_t op, const uint8_t* bytes, size_t length,
                               bool canSkipFreshFull);
  // a refusal not caused by one record names the packet
  static constexpr uint32_t kPacket = UINT32_MAX;
  // local flags on the staged node record
  static constexpr int kNodeFull = 1;
  static constexpr int kNodeCreated = 2;
  static constexpr int kNodeHasPaintProps = 4;
  struct Result {
    peach_status status;
    peach_node root;
    uint32_t operations = 0;
    uint32_t failed = kPacket;
    std::vector<int> exiting;
    uint16_t failedType = 0;
    const char* reason = nullptr;
    bool topologyChanged = false;
  };
  struct Changes {
    bool full;
    std::vector<int> before;
    std::vector<int> after;
    std::vector<int> textEdits;
    struct ChildEdit {
      int parent;
      int child;
      bool added;
    };
    std::vector<ChildEdit> childEdits;
    std::vector<int> positionMoves;
  };
  using Observe = void (*)(void* user, Changes changes);
  static constexpr int kAwaitingPixels = 3;
  using ClassifyLayerMotion = int (*)(void* user, int slot, uint16_t type,
                                      const uint8_t* bytes, uint32_t length);
  using ApplyFreshBatch = size_t (*)(void* user, const ImportedRecord* records, size_t count,
                                     const peach_node* handles, uint32_t fastFlags);
  using Reparent = void (*)(void* user, int slot, peach_node node);
  static constexpr uint32_t kFastSkipCreatedFrame = 1u << 0;
  static constexpr uint32_t kFastSkipGuestViewApply = 1u << 1;
  static constexpr uint32_t kFastAdoptHitDirect = 1u << 2;
  static constexpr uint32_t kFastSkipHitApply = 1u << 3;
  static constexpr uint32_t kFastSkipCreatedNode = 1u << 4;
  static constexpr uint32_t kFastSkipFreshOnChildren = 1u << 5;
  static constexpr uint32_t kFastSkipFreshAuthoredChildren = 1u << 6;
  static constexpr uint32_t kFastDirectValidate = 1u << 7;
  static constexpr uint32_t kFastStripRemote = 1u << 8;
  static constexpr uint32_t kFastIncrementalFull = 1u << 9;
  static constexpr uint32_t kNonVisualNames = 1u << 10;
  Result apply(const void* bytes, size_t length, Validate validate, Txn::Apply apply, void* user,
               Observe observe = nullptr, const int32_t* exits = nullptr, size_t exitCount = 0,
               ClassifyLayerMotion classifyLayerMotion = nullptr, bool skipNonVisual = false,
               uint32_t fastApplyFlags = 0, bool* freshTreeOut = nullptr,
               ApplyFreshBatch applyFresh = nullptr, Reparent onReparent = nullptr);
  // the receiver can drop one generation or all surfaces of an ended publisher
  peach_status forget(const peach_scene_owner& scope);
  peach_node mountRetained(const peach_scene_owner& scope, int32_t tag, const peach_rect& frame);
  peach_status releaseExit(const peach_scene_owner& scope, int32_t tag, std::vector<int32_t>& released);
  peach_node resolve(const peach_scene_identity& identity) const;
  // the live local node an owner's current generation imported under a tag
  peach_node tagged(uint64_t publisher, uint32_t surface, int32_t tag) const;
  std::vector<peach_node> elements(const peach_scene_owner& scope) const;
  std::vector<peach_node> scrollElements(const peach_scene_owner& scope) const;
  struct OwnerState {
    uint32_t generation;
    peach_node root;
  };
  std::optional<OwnerState> ownerState(uint64_t publisher, uint32_t surface) const;
  void retired(peach_node node);
  bool bulkRetiring() const { return bulkRetiring_; }
  void snapshot(SnapshotWriter& out) const;
  void restore(SnapshotReader& in);

 private:
  static size_t hash(uint64_t x) {
    x ^= x >> 33;
    x *= 0xff51afd7ed558ccdULL;
    return static_cast<size_t>(x ^ (x >> 33));
  }
  template <typename Key> class LocalHandles {
   public:
    using Entry = std::pair<Key, peach_node>;

    bool empty() const { return size_ == 0; }
    size_t size() const { return size_; }
    const std::vector<Entry>& buckets() const { return buckets_; }
    void clear() {
      if (size_) std::fill(buckets_.begin(), buckets_.end(), Entry{});
      size_ = 0;
    }
    void reserve(size_t count) {
      if (count <= buckets_.size() / 2) return;
      size_t capacity = std::max<size_t>(8, buckets_.size());
      while (count > capacity / 2) capacity *= 2;
      std::vector<Entry> next(capacity);
      next.swap(buckets_);
      for (const auto& entry : next)
        if (entry.second) buckets_[locate(entry.first)] = entry;
    }
    peach_node get(Key key) const {
      return empty() ? PEACH_NODE_NONE : buckets_[locate(key)].second;
    }
    void set(Key key, peach_node local) {
      size_t slot = buckets_.empty() ? 0 : locate(key);
      if (buckets_.empty() || !buckets_[slot].second) {
        if (size_ == buckets_.size() / 2) {
          reserve(size_ + 1);
          slot = locate(key);
        }
        ++size_;
      }
      buckets_[slot] = {key, local};
    }
    void insertUnique(Key key, peach_node local) {
      const size_t mask = buckets_.size() - 1;
      size_t i = hash(key) & mask;
      while (buckets_[i].second) i = (i + 1) & mask;
      buckets_[i] = {key, local};
      ++size_;
    }
    void erase(Key key) {
      if (empty()) return;
      size_t hole = locate(key);
      if (!buckets_[hole].second) return;
      const size_t mask = buckets_.size() - 1;
      // close the probe chain so misses still stop at the first empty bucket.
      for (size_t i = (hole + 1) & mask; buckets_[i].second; i = (i + 1) & mask) {
        const size_t home = hash(buckets_[i].first) & mask;
        if (((hole - home) & mask) < ((i - home) & mask)) {
          buckets_[hole] = buckets_[i];
          hole = i;
        }
      }
      buckets_[hole] = Entry{};
      --size_;
    }

   private:
    size_t locate(Key key) const {
      const size_t mask = buckets_.size() - 1;
      size_t i = hash(key) & mask;
      while (buckets_[i].second && buckets_[i].first != key) i = (i + 1) & mask;
      return i;
    }

    // only local handles are sentinels. retained identities and tags can be zero.
    std::vector<Entry> buckets_;
    size_t size_ = 0;
  };
  struct NodeDigest {
    struct Part {
      uint64_t a = 0;
      uint64_t b = 0;
      bool operator==(const Part&) const = default;
    };
    // lanes and style arrive alone in most deltas, which replace their part
    Part rest, lanes, style;
    uint64_t records = 0;
    bool operator==(const NodeDigest&) const = default;
    bool sameRest(const NodeDigest& other) const { return rest == other.rest && records == other.records; }
  };
  using NodeHandles = LocalHandles<peach_node>;
  struct Owner {
    uint32_t generation = 0;
    uint64_t sequence = 0;
    bool retired = false;
    peach_node root = PEACH_NODE_NONE;
    NodeHandles nodes, retained, scrolls;
    std::unordered_map<peach_node, NodeDigest> nodeDigests;
    mutable LocalHandles<int32_t> tags;
    mutable bool tagsDirty = false;
  };
  struct PacketNode {
    peach_node remote;
    peach_node old;
    peach_node added = PEACH_NODE_NONE;
    uint64_t records = 0;
    NodeDigest digest{};
    const uint8_t* nodeBytes = nullptr;
    const uint8_t* frameBytes = nullptr;
    const uint8_t* cssPaintParentBytes = nullptr;
    uint8_t kind = 0;
    bool positionOnlyFrame = false;
    bool hasOtherVisual = false;
    bool positionMoveRecorded = false;
    bool hasUnsafeRemoteRef = false;
    bool stateUnchanged = false;
    // a full batch repeats all but the node's lanes or style
    bool restUnchanged = false;
    bool has(uint16_t type) const { return records & (uint64_t{1} << type); }
  };
  struct FreshChildrenRec {
    const uint8_t* bytes;
    uint32_t length;
    uint32_t nodeIndex;
  };
  struct PacketBucket {
    uint32_t epoch = 0;
    uint32_t index = 0;
  };
  size_t packetBucket(peach_node remote) const;
  uint32_t packetNode(peach_node remote, const NodeHandles* oldNodes);
  void ensureTags(const Owner& owner) const;
  void indexScrolls(Owner& owner) const;
  void updateScrollIndex(Owner& owner, peach_node handle) const;
  Table& table_;
  std::map<std::pair<uint64_t, uint32_t>, Owner> owners_;
  std::vector<PacketBucket> packetBuckets_;
  std::vector<PacketNode> packetNodes_;
  std::vector<ImportedRecord> records_;
  std::vector<int32_t> dfsPending_;
  std::vector<uint32_t> declarations_, parents_, releases_, specialFresh_;
  std::vector<uint32_t> freshNodes_;
  std::vector<uint8_t> freshKinds_;
  std::vector<FreshChildrenRec> freshChildrenRecs_;
  std::vector<peach_node> freshNodeHandles_;
  NodeHandles newRetained_;
  std::vector<uint32_t> seenStamp_;
  std::vector<uint32_t> overrideStamp_;
  std::vector<std::pair<uint32_t, uint32_t>> overrideSpan_;
  std::vector<int32_t> resolvedChildren_;
  std::vector<int32_t> freshParents_;
  std::vector<uint32_t> deltaStamp_;
  std::vector<int32_t> inDelta_;
  std::vector<uint32_t> parentStamp_;
  std::vector<int32_t> newParent_;
  std::vector<uint32_t> cycleStamp_;
  uint32_t epoch_ = 0;
  uint32_t cycleEpoch_ = 0;
  bool bulkRetiring_ = false;
};

int32_t validatePaintStyleImport(const uint8_t* bytes, size_t length,
                                 bool stripRemote, bool canSkipFreshFull);
int32_t validatePaintPropsImport(const uint8_t* bytes, size_t length, bool stripDefault);

}  // namespace peach_core_scene

#endif
