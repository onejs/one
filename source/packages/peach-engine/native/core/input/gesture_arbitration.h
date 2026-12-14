#ifndef PEACH_CORE_INPUT_GESTURE_ARBITRATION_H_
#define PEACH_CORE_INPUT_GESTURE_ARBITRATION_H_

// react-native-gesture-handler's orchestrator over recognizers that advance
// on their own: recognizers may move their private state eagerly, but no
// state or update observer sees an activation until every relation between
// them has resolved. callbacks run synchronously where the orchestrator
// publishes, so an observer may re-enter it.

#include <map>
#include <memory>
#include <set>
#include <unordered_map>
#include <utility>
#include <vector>

namespace peach::arbitration {

// react-native-gesture-handler's numbering
enum State : int { kUndetermined = 0, kFailed = 1, kBegan = 2, kCancelled = 3, kActive = 4, kEnd = 5 };
enum class GroupKind : int { kRace = 1, kExclusive = 2, kSimultaneous = 3 };

struct Owner {
  double peer_epoch = 0;
  int surface = 0;
  double generation = 0;
  bool operator==(const Owner& other) const {
    return peer_epoch == other.peer_epoch && surface == other.surface && generation == other.generation;
  }
};

struct Group {
  GroupKind kind = GroupKind::kRace;
  std::vector<std::vector<int>> members;
  bool operator==(const Group&) const = default;
};

struct Relation {
  int tag = 0;
  std::vector<int> simultaneous_with, require_to_fail, blocks_external;
};

// one detector's handlers and their relations, as its owner last sent them
struct Graph {
  int detector = 0;
  Owner owner;
  double generation = 0, revision = 0;
  std::vector<int> members;
  std::vector<Group> groups;
  std::vector<Relation> relations;
  // the graph as received, which a resend of the same revision must match
  std::vector<double> encoded;
};

struct Policy {
  bool continuous = false, native_view = false, disallow_interruption = false, yields_to_continuous = false;
  bool target_actions = false;
  bool hover = false;
  bool operator==(const Policy&) const = default;
};

// a recognition event the host holds under id
struct EventRef {
  int id = 0, tag = 0, state = kUndetermined, old_state = kUndetermined;
};

struct UIKitMetadata {
  // the view followed by its ancestors; peers keep the touch path's order
  std::vector<int> views, peers;
  int order = 0;
};

class Callbacks {
 public:
  // publishes the event, with old_state in place of its own when not -1
  virtual void emit(const EventRef& event, int old_state) = 0;
  // cancels tag's recognizer with source's payload as CANCELLED from old_state;
  // visible says whether observers see it
  virtual void cancel(const EventRef& source, int tag, int old_state, bool visible) = 0;
  virtual bool uikit_should_begin(int tag) { return true; }
  virtual bool uikit_requires_failure(int tag, int other) { return false; }
  virtual bool uikit_simultaneous(int tag, int other) { return false; }
  virtual bool uikit_can_prevent(int tag, int other) { return true; }
  virtual bool uikit_can_be_prevented(int tag, int other) { return true; }
  virtual void uikit_untrack(int tag) {}

 protected:
  ~Callbacks() = default;
};

// a map that iterates in insertion order, as javascript's does
template <class K, class V>
class OrderedMap {
 public:
  OrderedMap() = default;
  explicit OrderedMap(std::vector<std::pair<K, V>> items) : items_(std::move(items)) {}

  V* find(const K& key) {
    for (auto& item : items_)
      if (item.first == key) return &item.second;
    return nullptr;
  }
  const V* find(const K& key) const {
    for (const auto& item : items_)
      if (item.first == key) return &item.second;
    return nullptr;
  }
  bool has(const K& key) const { return find(key) != nullptr; }
  void set(const K& key, V value) {
    if (V* existing = find(key))
      *existing = std::move(value);
    else
      items_.emplace_back(key, std::move(value));
  }
  void erase(const K& key) {
    for (auto it = items_.begin(); it != items_.end(); ++it) {
      if (it->first == key) {
        items_.erase(it);
        return;
      }
    }
  }
  void clear() { items_.clear(); }
  size_t size() const { return items_.size(); }
  const std::vector<std::pair<K, V>>& items() const { return items_; }

 private:
  std::vector<std::pair<K, V>> items_;
};

class Arbitrator {
 public:
  // false when the graph is stale, belongs to another owner or claims
  // another detector's handler
  bool upsert(Graph graph, Callbacks& callbacks);
  void set_config_relations(Relation relation, const std::vector<Group>& groups);
  void drop(int tag, Callbacks& callbacks);
  void clear();
  void clear_owner(const Owner& owner);
  void handle(const EventRef& event, Callbacks& callbacks);

  bool should_emit_update(int tag) const;
  // the state last published for tag, or fallback
  int visible(int tag, int fallback) const { return visible_or(tag, fallback); }
  void set_tracked_pointers(int tag, const std::vector<int>& pointers);
  const std::vector<int>* tracked_pointers(int tag) const;
  void configure(int tag, const Policy& policy);
  bool allows_simultaneous(int a, int b) const { return simultaneous(a, b); }
  bool allows_activation(int tag) const;
  bool blocks_native_input(int tag) const;
  bool has_blocking_relation(int a, int b) const;
  bool has_pending_events() const { return pending_.size() || uikit_pending_.size(); }
  void set_coexists_with_native_views(int tag, bool value);
  void set_uikit_recognizer(int tag, UIKitMetadata metadata);
  int uikit_pending_state(int tag) const;
  void clear_uikit_pending(int tag);
  void reset_uikit_stream(int tag);
  bool uikit_waits_on_undecided(int tag, Callbacks& callbacks) const;
  void begin_uikit_end_batch();
  void end_uikit_end_batch(const std::vector<int>& fed, Callbacks& callbacks);

  size_t graph_count() const { return graphs_.size() + !config_relations_.empty(); }
  size_t retired_count() const { return retired_.size(); }
  size_t tag_count() const { return graph_by_tag_.size() + config_relations_.size(); }
  // the event ids the arbitrator still holds
  void live_events(std::vector<int>& out) const;

 private:
  using GraphPtr = std::shared_ptr<const Graph>;
  using Queue = std::shared_ptr<std::vector<EventRef>>;
  using RelationIndex = std::map<int, std::set<int>>;
  struct ConfigRelations {
    Relation relation;
    std::vector<Group> groups;
  };

  const Relation* relation(int tag) const;
  template <class Match> bool any_group(int tag, Match match) const;
  void index_config(const ConfigRelations& config, bool add);
  bool simultaneous(int a, int b) const;
  bool same_graph(int a, int b) const;
  bool same_owner(int a, int b) const;
  Policy policy_for(int tag) const;
  bool common_pointers(int a, int b) const;
  bool active_winner_against(int tag) const;
  bool native_view_interruptible(const Policy& native_view, int other) const;
  bool coexists_with_active_native(int candidate, int native_tag) const;
  bool active_blocks_beginning(int active, int candidate) const;
  bool should_cancel_active(int loser, int winner, const Policy& winner_policy) const;
  std::vector<int> blockers_for(int tag) const;
  bool blocker_pending(int blocker, int waiter) const;
  bool blocker_won(int tag) const;
  int visible_or(int tag, int fallback) const;
  void cancel(int tag, const EventRef& event, Callbacks& callbacks);
  void cancel_competing(int winner, const EventRef& event, Callbacks& callbacks);
  void resolve_waiters(int blocker, int blocker_state, Callbacks& callbacks);
  void reevaluate_waiter(int tag, Callbacks& callbacks);
  bool uikit_requires_failure(int tag, int other, Callbacks& callbacks) const;
  bool uikit_simultaneous(int tag, int other, Callbacks& callbacks) const;
  void handle_uikit(const EventRef& event, Callbacks& callbacks);
  void resolve_uikit_waiters(int tag, int state, Callbacks& callbacks);

  OrderedMap<int, GraphPtr> graphs_;
  std::vector<std::pair<Owner, double>> retired_;
  OrderedMap<int, GraphPtr> graph_by_tag_;
  std::map<int, ConfigRelations> config_relations_;
  RelationIndex config_group_sources_;
  RelationIndex config_blockers_;
  OrderedMap<int, int> visible_;
  OrderedMap<int, Queue> pending_;
  OrderedMap<int, bool> suppressed_;
  OrderedMap<int, EventRef> last_event_;
  OrderedMap<int, std::vector<int>> pointers_;
  std::unordered_map<int, Policy> policies_;
  // handlers the host marked as coexisting with a native scroll on their
  // touch path (strict ancestor, no blocking edge): uikit never cancels
  // ancestor recognizers when a scroll view tracks
  OrderedMap<int, bool> coexists_;
  OrderedMap<int, UIKitMetadata> uikit_;
  OrderedMap<int, EventRef> uikit_pending_;
  std::vector<std::vector<EventRef>> uikit_batches_;
};

}  // namespace peach::arbitration

#endif
