#include "gesture_arbitration.h"
#include "../trace.h"

#include <algorithm>
#include <unordered_set>

namespace peach::arbitration {

namespace {

bool contains(const std::vector<int>& values, int value) {
  return std::find(values.begin(), values.end(), value) != values.end();
}

int member_index(const Group& group, int tag) {
  for (size_t i = 0; i < group.members.size(); i++)
    if (contains(group.members[i], tag)) return static_cast<int>(i);
  return -1;
}

bool terminal(int state) { return state == kFailed || state == kCancelled || state == kEnd; }

// the arena trace's decision on an event: its tag and state, the outcome and
// the blocker that decided it
void decided(const EventRef& event, peach_trace::ArenaDecision outcome, int blocker = -1) {
  if (!peach_trace::on(peach_trace::kArena)) return;
  peach_trace::Record& record = peach_trace::push(peach_trace::kArena, peach_trace::kDecision);
  record.i[0] = event.tag;
  record.i[1] = event.state;
  record.i[2] = outcome;
  record.i[3] = blocker;
}

}  // namespace

bool Arbitrator::upsert(Graph incoming, Callbacks& callbacks) {
  const GraphPtr graph = std::make_shared<const Graph>(std::move(incoming));
  const GraphPtr* found = graphs_.find(graph->detector);
  const GraphPtr current = found ? *found : nullptr;
  if (!current) {
    double retired = 0;
    for (const auto& entry : retired_)
      if (entry.first == graph->owner) retired = entry.second;
    if (graph->generation <= retired) return false;
  }
  if (current) {
    if (current->owner.surface != graph->owner.surface || current->owner.generation != graph->owner.generation)
      return false;
    if (graph->generation < current->generation) return false;
    if (current->generation == graph->generation && current->revision > graph->revision) return false;
    if (current->generation == graph->generation && current->revision == graph->revision)
      return current->encoded == graph->encoded;
  }
  std::unordered_set<int> incoming_tags(graph->members.begin(), graph->members.end());
  for (int tag : incoming_tags)
    if (config_relations_.contains(tag)) return false;
  std::vector<std::pair<int, GraphPtr>> owners;
  owners.reserve(incoming_tags.size());
  for (const auto& entry : graph_by_tag_.items()) {
    if (entry.second->detector == graph->detector) continue;
    if (incoming_tags.contains(entry.first)) return false;
    owners.push_back(entry);
  }
  std::vector<int> dropped;
  if (current)
    for (int tag : current->members)
      if (!incoming_tags.contains(tag)) dropped.push_back(tag);
  std::vector<int> waiters;
  if (!dropped.empty()) {
    for (const auto& entry : pending_.items()) {
      const std::vector<int> blockers = blockers_for(entry.first);
      if (std::any_of(dropped.begin(), dropped.end(), [&](int tag) { return contains(blockers, tag); }))
        waiters.push_back(entry.first);
    }
  }
  for (int tag : dropped) {
    pending_.erase(tag);
    suppressed_.erase(tag);
    visible_.erase(tag);
    pointers_.erase(tag);
    policy_.erase(tag);
    uikit_.erase(tag);
    uikit_pending_.erase(tag);
  }
  for (int tag : graph->members)
    if (incoming_tags.erase(tag)) owners.emplace_back(tag, graph);
  graphs_.set(graph->detector, graph);
  graph_by_tag_ = OrderedMap(std::move(owners));
  for (int tag : waiters) reevaluate_waiter(tag, callbacks);
  return true;
}

void Arbitrator::index_config(const ConfigRelations& config, bool add) {
  const auto index = [&](RelationIndex& edges, int target) {
    if (add) {
      edges[target].insert(config.relation.tag);
    } else if (auto found = edges.find(target); found != edges.end()) {
      found->second.erase(config.relation.tag);
      if (found->second.empty()) edges.erase(found);
    }
  };
  for (int blocked : config.relation.blocks_external) index(config_blockers_, blocked);
  for (const auto& group : config.groups)
    for (const auto& branch : group.members)
      for (int member : branch) index(config_group_sources_, member);
}

void Arbitrator::set_config_relations(Relation relation, const std::vector<Group>& groups) {
  auto& config = config_relations_[relation.tag];
  index_config(config, false);
  config = {std::move(relation), groups};
  index_config(config, true);
}

void Arbitrator::drop(int tag, Callbacks& callbacks) {
  auto config = config_relations_.find(tag);
  const bool configured = config != config_relations_.end();
  std::vector<int> config_waiters;
  if (configured) {
    for (const auto& entry : pending_.items()) {
      const auto sources = config_group_sources_.find(entry.first);
      if ((sources != config_group_sources_.end() && sources->second.contains(tag)) ||
          contains(blockers_for(entry.first), tag))
        config_waiters.push_back(entry.first);
    }
    index_config(config->second, false);
    config_relations_.erase(config);
  }
  const GraphPtr* found = graph_by_tag_.find(tag);
  const GraphPtr graph = found ? *found : nullptr;
  graph_by_tag_.erase(tag);
  visible_.erase(tag);
  pending_.erase(tag);
  suppressed_.erase(tag);
  last_event_.erase(tag);
  pointers_.erase(tag);
  policy_.erase(tag);
  coexists_.erase(tag);
  uikit_.erase(tag);
  uikit_pending_.erase(tag);
  if (configured) {
    for (int waiter : config_waiters) reevaluate_waiter(waiter, callbacks);
  } else {
    resolve_waiters(tag, kFailed, callbacks);
  }
  resolve_uikit_waiters(tag, kFailed, callbacks);
  if (!graph) return;
  for (int member : graph->members) {
    const GraphPtr* owning = graph_by_tag_.find(member);
    if (owning && *owning == graph) return;
  }
  const GraphPtr* registered = graphs_.find(graph->detector);
  if (!registered || *registered != graph) return;
  graphs_.erase(graph->detector);
  for (auto& entry : retired_) {
    if (entry.first == graph->owner) {
      entry.second = std::max(entry.second, graph->generation);
      return;
    }
  }
  retired_.emplace_back(graph->owner, std::max(0.0, graph->generation));
}

void Arbitrator::clear() {
  graphs_.clear();
  retired_.clear();
  graph_by_tag_.clear();
  config_relations_.clear();
  config_group_sources_.clear();
  config_blockers_.clear();
  visible_.clear();
  pending_.clear();
  suppressed_.clear();
  last_event_.clear();
  pointers_.clear();
  policy_.clear();
  coexists_.clear();
  uikit_.clear();
  uikit_pending_.clear();
  uikit_batches_.clear();
}

void Arbitrator::clear_owner(const Owner& owner) {
  std::vector<GraphPtr> owned;
  for (const auto& entry : graphs_.items())
    if (entry.second->owner == owner) owned.push_back(entry.second);
  for (const GraphPtr& graph : owned) {
    for (int tag : graph->members) {
      graph_by_tag_.erase(tag);
      visible_.erase(tag);
      pending_.erase(tag);
      suppressed_.erase(tag);
      last_event_.erase(tag);
      pointers_.erase(tag);
      policy_.erase(tag);
      coexists_.erase(tag);
      uikit_.erase(tag);
      uikit_pending_.erase(tag);
    }
    graphs_.erase(graph->detector);
  }
  retired_.erase(std::remove_if(retired_.begin(), retired_.end(),
                                [&](const std::pair<Owner, double>& entry) { return entry.first == owner; }),
                 retired_.end());
}

void Arbitrator::handle(const EventRef& event, Callbacks& callbacks) {
  const int tag = event.tag;
  last_event_.set(tag, event);
  if (uikit_.has(tag)) {
    handle_uikit(event, callbacks);
    return;
  }
  const Policy* policy = policy_.find(tag);
  if (policy && policy->target_actions) {
    callbacks.emit(event, -1);
    return;
  }
  if (!config_relations_.contains(tag) && !graph_by_tag_.has(tag)) {
    decided(event, peach_trace::kUngraphed);
    visible_.set(tag, event.state);
    callbacks.emit(event, -1);
    return;
  }
  if (event.state == kBegan) {
    if (suppressed_.has(tag) && active_winner_against(tag)) {
      decided(event, peach_trace::kSuppressed);
      return;
    }
    decided(event, peach_trace::kBeganShown);
    suppressed_.erase(tag);
    pending_.erase(tag);
    visible_.set(tag, kBegan);
    callbacks.emit(event, -1);
    return;
  }
  if (suppressed_.has(tag)) {
    decided(event, peach_trace::kSuppressed);
    return;
  }
  if (Queue* queue = pending_.find(tag)) {
    if (event.state == kFailed || event.state == kCancelled) {
      decided(event, peach_trace::kWaiterTerminal);
      // recognizers advance privately while awaiting. a waiter that fails or
      // cancels before its blocker resolves is terminal now: publish BEGAN to
      // terminal, never its buffered ACTIVE
      pending_.erase(tag);
      visible_.set(tag, event.state);
      callbacks.emit(event, kBegan);
      resolve_waiters(tag, event.state, callbacks);
      return;
    }
    decided(event, peach_trace::kBuffered);
    std::vector<EventRef>& events = **queue;
    if (event.state == kActive && !events.empty() && events[0].state == kActive)
      events[0] = event;
    else
      events.push_back(event);
    return;
  }
  if (event.state == kActive) {
    const std::vector<int> blockers = blockers_for(tag);
    for (int blocker : blockers) {
      if (blocker_won(blocker)) {
        decided(event, peach_trace::kBlockerWon, blocker);
        cancel(tag, event, callbacks);
        return;
      }
    }
    for (int blocker : blockers) {
      if (blocker_pending(blocker, tag)) {
        decided(event, peach_trace::kAwaitsBlocker, blocker);
        pending_.set(tag, std::make_shared<std::vector<EventRef>>(1, event));
        return;
      }
    }
    decided(event, peach_trace::kWon);
    visible_.set(tag, kActive);
    cancel_competing(tag, event, callbacks);
    callbacks.emit(event, -1);
    return;
  }
  decided(event, peach_trace::kShown);
  visible_.set(tag, event.state);
  callbacks.emit(event, -1);
  if (terminal(event.state)) resolve_waiters(tag, event.state, callbacks);
}

bool Arbitrator::should_emit_update(int tag) const { return !suppressed_.has(tag) && !pending_.has(tag); }

void Arbitrator::set_tracked_pointers(int tag, const std::vector<int>& pointers) {
  if (pointers.empty()) {
    pointers_.erase(tag);
    return;
  }
  std::vector<int> unique;
  for (int pointer : pointers)
    if (!contains(unique, pointer)) unique.push_back(pointer);
  pointers_.set(tag, std::move(unique));
}

const std::vector<int>* Arbitrator::tracked_pointers(int tag) const { return pointers_.find(tag); }

void Arbitrator::configure(int tag, const Policy& policy) {
  policy_.set(tag, policy);
  if (policy.target_actions) {
    visible_.erase(tag);
    pending_.erase(tag);
    suppressed_.erase(tag);
  }
}

bool Arbitrator::allows_activation(int tag) const {
  if (suppressed_.has(tag)) return false;
  for (int blocker : blockers_for(tag))
    if (blocker_won(blocker) || blocker_pending(blocker, tag)) return false;
  return true;
}

bool Arbitrator::blocks_native_input(int tag) const {
  for (int blocker : blockers_for(tag))
    if (common_pointers(blocker, tag) && (blocker_won(blocker) || blocker_pending(blocker, tag)))
      return true;
  return false;
}

bool Arbitrator::has_blocking_relation(int a, int b) const {
  const Relation* first = relation(a);
  const Relation* second = relation(b);
  return (first && contains(first->require_to_fail, b)) || (second && contains(second->require_to_fail, a)) ||
         (first && contains(first->blocks_external, b)) || (second && contains(second->blocks_external, a));
}

void Arbitrator::set_coexists_with_native_views(int tag, bool value) {
  if (value)
    coexists_.set(tag, true);
  else
    coexists_.erase(tag);
}

void Arbitrator::live_events(std::vector<int>& out) const {
  out.clear();
  for (const auto& entry : last_event_.items()) out.push_back(entry.second.id);
  for (const auto& entry : pending_.items())
    for (const EventRef& event : *entry.second) out.push_back(event.id);
  for (const auto& entry : uikit_pending_.items()) out.push_back(entry.second.id);
  for (const auto& batch : uikit_batches_)
    for (const EventRef& event : batch) out.push_back(event.id);
}

void Arbitrator::set_uikit_recognizer(int tag, UIKitMetadata metadata) { uikit_.set(tag, std::move(metadata)); }

int Arbitrator::uikit_pending_state(int tag) const {
  const EventRef* event = uikit_pending_.find(tag);
  return event ? event->state : -1;
}

void Arbitrator::clear_uikit_pending(int tag) { uikit_pending_.erase(tag); }

void Arbitrator::reset_uikit_stream(int tag) {
  if (!terminal(visible_or(tag, kUndetermined))) return;
  visible_.erase(tag);
  last_event_.erase(tag);
  pending_.erase(tag);
  suppressed_.erase(tag);
  uikit_pending_.erase(tag);
}

bool Arbitrator::uikit_requires_failure(int tag, int other, Callbacks& callbacks) const {
  const Relation* own = relation(tag);
  return (own && contains(own->require_to_fail, other)) || callbacks.uikit_requires_failure(tag, other);
}

bool Arbitrator::uikit_simultaneous(int tag, int other, Callbacks& callbacks) const {
  return simultaneous(tag, other) || callbacks.uikit_simultaneous(tag, other);
}

bool Arbitrator::uikit_waits_on_undecided(int tag, Callbacks& callbacks) const {
  const UIKitMetadata* metadata = uikit_.find(tag);
  if (!metadata) return false;
  const auto peers = metadata->peers;
  for (int other : peers)
    if (visible_or(other, kUndetermined) == kUndetermined && common_pointers(tag, other) &&
        uikit_requires_failure(tag, other, callbacks)) return true;
  return false;
}

void Arbitrator::resolve_uikit_waiters(int tag, int state, Callbacks& callbacks) {
  if (state != kFailed && state != kBegan && state != kEnd && state != kCancelled) return;
  std::vector<int> waiters;
  for (const auto& entry : uikit_pending_.items()) {
    const Relation* own = relation(entry.first);
    if (own && contains(own->require_to_fail, tag)) waiters.push_back(entry.first);
  }
  for (int waiter : waiters) {
    const EventRef* pending = uikit_pending_.find(waiter);
    if (!pending) continue;
    EventRef event = *pending;
    uikit_pending_.erase(waiter);
    if (state != kFailed) event.state = kFailed;
    handle(event, callbacks);
  }
}

void Arbitrator::handle_uikit(const EventRef& event, Callbacks& callbacks) {
  if (event.state == kFailed || event.state == kCancelled || event.state == kUndetermined)
    uikit_pending_.erase(event.tag);
  const int old = visible_or(event.tag, kUndetermined);
  if (event.state == old && event.state != kActive) return;
  visible_.set(event.tag, event.state);
  if (event.state == kBegan || (event.state == kEnd && old == kUndetermined)) {
    if (!callbacks.uikit_should_begin(event.tag)) {
      EventRef failed = event;
      failed.state = kFailed;
      handle(failed, callbacks);
      return;
    }
    if (!uikit_batches_.empty()) {
      if (event.state == kEnd) uikit_pending_.erase(event.tag);
    } else {
      const UIKitMetadata* metadata = uikit_.find(event.tag);
      const auto peers = metadata ? metadata->peers : std::vector<int>{};
      for (int other : peers) {
        if (!common_pointers(event.tag, other)) continue;
        const int state = visible_or(other, kUndetermined);
        if (uikit_requires_failure(event.tag, other, callbacks)) {
          if (state == kFailed) continue;
          if (state == kUndetermined) {
            uikit_pending_.set(event.tag, event);
            visible_.set(event.tag, kUndetermined);
            return;
          }
          EventRef failed = event;
          failed.state = kFailed;
          handle(failed, callbacks);
          return;
        }
        if ((state == kBegan || state == kActive || state == kEnd) &&
            !uikit_simultaneous(event.tag, other, callbacks)) {
          EventRef failed = event;
          failed.state = kFailed;
          handle(failed, callbacks);
          return;
        }
      }
    }
  }
  if (!uikit_.has(event.tag) || visible_or(event.tag, kUndetermined) != event.state) return;
  if (event.state == kEnd && old == kUndetermined && !uikit_batches_.empty()) {
    auto& batch = uikit_batches_.back();
    if (std::none_of(batch.begin(), batch.end(), [&](const EventRef& other) { return other.tag == event.tag; }))
      batch.push_back(event);
  } else if (event.state == kBegan || event.state == kActive || event.state == kEnd) {
    callbacks.emit(event, old);
  }
  resolve_uikit_waiters(event.tag, visible_or(event.tag, kUndetermined), callbacks);
}

void Arbitrator::begin_uikit_end_batch() { uikit_batches_.emplace_back(); }

void Arbitrator::end_uikit_end_batch(const std::vector<int>& fed, Callbacks& callbacks) {
  if (uikit_batches_.empty()) return;
  auto rank = std::move(uikit_batches_.back());
  uikit_batches_.pop_back();
  std::erase_if(rank, [&](const EventRef& event) { return visible_or(event.tag, kUndetermined) != kEnd; });
  const auto metadata = [&](int tag) {
    const UIKitMetadata* found = uikit_.find(tag);
    return found ? *found : UIKitMetadata{};
  };
  std::stable_sort(rank.begin(), rank.end(), [&](const EventRef& a, const EventRef& b) {
    const auto first = metadata(a.tag), second = metadata(b.tag);
    if (first.views.size() != second.views.size()) return first.views.size() > second.views.size();
    if (!first.views.empty() && !second.views.empty() && first.views.front() == second.views.front())
      return first.order > second.order;
    return false;
  });
  std::vector<int> alive;
  for (const auto& event : rank) alive.push_back(event.tag);
  const auto retire = [&](const EventRef& event) {
    std::erase(alive, event.tag);
    EventRef failed = event;
    failed.state = kFailed;
    handle(failed, callbacks);
  };
  for (const auto& waiter : rank) {
    if (!contains(alive, waiter.tag)) continue;
    for (int other : fed) {
      const int state = visible_or(other, kUndetermined);
      if (state != kBegan && state != kActive && state != kEnd) continue;
      if (std::any_of(rank.begin(), rank.end(), [&](const EventRef& event) { return event.tag == other; })) continue;
      if (uikit_requires_failure(waiter.tag, other, callbacks)) {
        retire(waiter);
        break;
      }
    }
  }
  for (const auto& visitor : rank) {
    if (!contains(alive, visitor.tag)) continue;
    for (const auto& other : rank) {
      if (other.tag == visitor.tag || !contains(alive, other.tag)) continue;
      if (uikit_requires_failure(other.tag, visitor.tag, callbacks)) retire(other);
      else if (uikit_requires_failure(visitor.tag, other.tag, callbacks) ||
               uikit_simultaneous(visitor.tag, other.tag, callbacks) ||
               !callbacks.uikit_can_prevent(visitor.tag, other.tag) ||
               !callbacks.uikit_can_be_prevented(other.tag, visitor.tag)) continue;
      else retire(other);
    }
  }
  for (const auto& loser : rank) {
    if (contains(alive, loser.tag)) continue;
    const auto own = metadata(loser.tag);
    if (own.views.empty()) continue;
    for (int winner : alive) {
      if (contains(metadata(winner).views, own.views.front())) {
        callbacks.uikit_untrack(loser.tag);
        break;
      }
    }
  }
  for (auto it = rank.rbegin(); it != rank.rend(); ++it)
    if (contains(alive, it->tag)) callbacks.emit(*it, -1);
}

const Relation* Arbitrator::relation(int tag) const {
  const auto config = config_relations_.find(tag);
  if (config != config_relations_.end()) return &config->second.relation;
  const GraphPtr* graph = graph_by_tag_.find(tag);
  if (!graph) return nullptr;
  for (const Relation& relation : (*graph)->relations)
    if (relation.tag == tag) return &relation;
  return nullptr;
}

template <class Match>
bool Arbitrator::any_group(int tag, Match match) const {
  if (config_relations_.contains(tag)) {
    const auto sources = config_group_sources_.find(tag);
    if (sources != config_group_sources_.end())
      for (int source : sources->second)
        for (const Group& group : config_relations_.at(source).groups)
          if (match(group)) return true;
    return false;
  }
  const GraphPtr* graph = graph_by_tag_.find(tag);
  return graph && std::any_of((*graph)->groups.begin(), (*graph)->groups.end(), match);
}

bool Arbitrator::simultaneous(int a, int b) const {
  const Relation* first = relation(a);
  const Relation* second = relation(b);
  if ((first && contains(first->simultaneous_with, b)) || (second && contains(second->simultaneous_with, a)))
    return true;
  return same_graph(a, b) && any_group(a, [&](const Group& group) {
    if (group.kind != GroupKind::kSimultaneous) return false;
    const int first_member = member_index(group, a);
    const int second_member = member_index(group, b);
    return first_member >= 0 && second_member >= 0 && first_member != second_member;
  });
}

bool Arbitrator::same_graph(int a, int b) const {
  if (config_relations_.contains(a)) return config_relations_.contains(b);
  const GraphPtr* first = graph_by_tag_.find(a);
  const GraphPtr* second = graph_by_tag_.find(b);
  return first && second && *first == *second;
}

bool Arbitrator::same_owner(int a, int b) const {
  if (config_relations_.contains(a)) return config_relations_.contains(b);
  const GraphPtr* first = graph_by_tag_.find(a);
  const GraphPtr* second = graph_by_tag_.find(b);
  return first && second && (*first)->owner == (*second)->owner;
}

bool Arbitrator::common_pointers(int a, int b) const {
  const Policy* first_policy = policy_.find(a);
  const Policy* second_policy = policy_.find(b);
  if ((first_policy && first_policy->target_actions) || (second_policy && second_policy->target_actions)) return false;
  if ((first_policy && first_policy->hover) != (second_policy && second_policy->hover)) return false;
  const std::vector<int>* first = pointers_.find(a);
  const std::vector<int>* second = pointers_.find(b);
  if (!first || !second) return false;
  for (int pointer : *first)
    if (contains(*second, pointer)) return true;
  return false;
}

int Arbitrator::visible_or(int tag, int fallback) const {
  const int* state = visible_.find(tag);
  return state ? *state : fallback;
}

bool Arbitrator::active_winner_against(int tag) const {
  const bool configured = config_relations_.contains(tag);
  if (any_group(tag, [&](const Group& group) {
    if (group.kind != GroupKind::kRace) return false;
    const int index = member_index(group, tag);
    if (index < 0) return false;
    for (size_t i = 0; i < group.members.size(); i++) {
      if (static_cast<int>(i) == index) continue;
      for (int other : group.members[i])
        if ((!configured || config_relations_.contains(other)) && !simultaneous(tag, other) &&
            visible_or(other, -1) == kActive) return true;
    }
    return false;
  })) return true;
  for (const auto& entry : visible_.items()) {
    const int other = entry.first;
    if (other == tag || entry.second != kActive || !same_owner(tag, other) || !common_pointers(tag, other)) continue;
    const Relation* relation_of_other = relation(other);
    const bool blocks = (relation_of_other && contains(relation_of_other->blocks_external, tag)) ||
                        (!contains(blockers_for(tag), other) && active_blocks_beginning(other, tag));
    if (blocks && !simultaneous(tag, other)) return true;
  }
  return false;
}

bool Arbitrator::native_view_interruptible(const Policy& native_view, int other) const {
  if (!native_view.disallow_interruption) return true;
  const Policy* policy = policy_.find(other);
  return native_view.yields_to_continuous && policy && policy->continuous;
}

bool Arbitrator::coexists_with_active_native(int candidate, int native_tag) const {
  const Policy* policy = policy_.find(native_tag);
  return policy && policy->native_view && coexists_.has(candidate) && !has_blocking_relation(candidate, native_tag);
}

bool Arbitrator::active_blocks_beginning(int active, int candidate) const {
  const Policy* policy = policy_.find(active);
  if (policy && policy->native_view) {
    if (coexists_with_active_native(candidate, active)) return false;
    return !native_view_interruptible(*policy, candidate);
  }
  const Policy* candidate_policy = policy_.find(candidate);
  return !(candidate_policy && candidate_policy->native_view);
}

bool Arbitrator::should_cancel_active(int loser, int winner) const {
  const Policy* loser_policy = policy_.find(loser);
  if (loser_policy && loser_policy->native_view) return native_view_interruptible(*loser_policy, winner);
  const Policy* winner_policy = policy_.find(winner);
  if (winner_policy && winner_policy->native_view) {
    if (coexists_with_active_native(loser, winner)) return false;
    return !native_view_interruptible(*winner_policy, loser);
  }
  return true;
}

std::vector<int> Arbitrator::blockers_for(int tag) const {
  std::vector<int> blockers;
  const auto add = [&](int blocker) {
    if (!contains(blockers, blocker)) blockers.push_back(blocker);
  };
  if (const Relation* own = relation(tag))
    for (int blocker : own->require_to_fail) add(blocker);
  const bool configured = config_relations_.contains(tag);
  any_group(tag, [&](const Group& group) {
    if (group.kind != GroupKind::kExclusive) return false;
    const int index = member_index(group, tag);
    for (int i = 0; i < index; i++)
      for (int blocker : group.members[static_cast<size_t>(i)])
        if (!configured || config_relations_.contains(blocker)) add(blocker);
    return false;
  });
  if (configured) {
    const auto sources = config_blockers_.find(tag);
    if (sources != config_blockers_.end())
      for (int blocker : sources->second) add(blocker);
  } else {
    for (const auto& entry : graphs_.items()) {
      const Graph& candidate = *entry.second;
      if (!same_owner(tag, candidate.members.empty() ? tag : candidate.members[0])) continue;
      for (const Relation& relation : candidate.relations)
        if (contains(relation.blocks_external, tag)) add(relation.tag);
    }
  }
  blockers.erase(std::remove_if(blockers.begin(), blockers.end(),
                                [&](int blocker) {
                                  const Policy* policy = policy_.find(blocker);
                                  return simultaneous(tag, blocker) || (policy && policy->target_actions);
                                }),
                 blockers.end());
  return blockers;
}

bool Arbitrator::blocker_pending(int blocker, int waiter) const {
  const int state = visible_or(blocker, kUndetermined);
  if (state == kBegan || state == kActive) return true;
  if (state != kUndetermined) return false;
  if (same_owner(blocker, waiter) && common_pointers(blocker, waiter)) {
    const Relation* waiter_relation = relation(waiter);
    const Relation* blocker_relation = relation(blocker);
    if ((waiter_relation && contains(waiter_relation->require_to_fail, blocker)) ||
        (blocker_relation && contains(blocker_relation->blocks_external, waiter)))
      return true;
  }
  return same_graph(waiter, blocker) && any_group(waiter, [&](const Group& group) {
    if (group.kind != GroupKind::kExclusive) return false;
    const int blocker_index = member_index(group, blocker);
    return blocker_index >= 0 && blocker_index < member_index(group, waiter);
  });
}

bool Arbitrator::blocker_won(int tag) const { return visible_or(tag, -1) == kEnd; }

void Arbitrator::cancel(int tag, const EventRef& event, Callbacks& callbacks) {
  const int old_state = visible_or(tag, event.old_state);
  pending_.erase(tag);
  suppressed_.set(tag, true);
  visible_.set(tag, kCancelled);
  EventRef source = event;
  source.tag = tag;
  if (const EventRef* last = last_event_.find(tag)) source = *last;
  if (peach_trace::on(peach_trace::kArena)) {
    peach_trace::Record& record = peach_trace::push(peach_trace::kArena, peach_trace::kCancel);
    record.i[0] = tag;
    record.i[1] = old_state;
    record.i[2] = old_state != kUndetermined ? 1 : 0;
  }
  // a native cancellation always commits and cleans up; observers see it only
  // from a begun state, so a finalize never comes without its begin
  callbacks.cancel(source, tag, old_state, old_state != kUndetermined);
  resolve_waiters(tag, kCancelled, callbacks);
}

void Arbitrator::cancel_competing(int winner, const EventRef& event, Callbacks& callbacks) {
  std::vector<int> losers;
  if (config_relations_.contains(winner)) {
    for (const auto& entry : pointers_.items())
      if (entry.first != winner && config_relations_.contains(entry.first) && common_pointers(winner, entry.first))
        losers.push_back(entry.first);
    std::sort(losers.begin(), losers.end());
  } else {
    for (const auto& entry : graph_by_tag_.items())
      if (entry.first != winner && same_owner(winner, entry.first) && common_pointers(winner, entry.first))
        losers.push_back(entry.first);
  }
  for (int loser : losers) {
    if (simultaneous(winner, loser) || suppressed_.has(loser) || coexists_with_active_native(loser, winner)) continue;
    const int state = visible_or(loser, kUndetermined);
    if (terminal(state)) continue;
    if (state == kActive && !should_cancel_active(loser, winner)) continue;
    // a waiter keeps advancing while its events are buffered; unless it was
    // already visible ACTIVE, its next ACTIVE waits for this winner's end
    if (state != kActive && contains(blockers_for(loser), winner)) continue;
    if (peach_trace::on(peach_trace::kArena)) {
      peach_trace::Record& record = peach_trace::push(peach_trace::kArena, peach_trace::kLost);
      record.i[0] = loser;
      record.i[1] = state;
      record.i[2] = winner;
    }
    EventRef lost = event;
    lost.tag = loser;
    lost.old_state = state;
    cancel(loser, lost, callbacks);
  }
}

void Arbitrator::resolve_waiters(int blocker, int blocker_state, Callbacks& callbacks) {
  std::vector<int> waiting;
  for (const auto& entry : pending_.items()) waiting.push_back(entry.first);
  for (const int tag : waiting) {
    // an earlier waiter's callbacks may have resolved this one, or queued
    // more onto it
    const Queue* live = pending_.find(tag);
    if (!live) continue;
    const std::vector<int> blockers = blockers_for(tag);
    if (!contains(blockers, blocker)) continue;
    const std::vector<EventRef> events = **live;
    bool won = blocker_state == kActive || blocker_state == kEnd;
    for (int other : blockers) won = won || blocker_won(other);
    if (won) {
      if (!events.empty()) cancel(tag, events.back(), callbacks);
      continue;
    }
    bool waits = false;
    for (int other : blockers) waits = waits || blocker_pending(other, tag);
    if (waits) continue;
    pending_.erase(tag);
    for (const EventRef& event : events) handle(event, callbacks);
  }
}

void Arbitrator::reevaluate_waiter(int tag, Callbacks& callbacks) {
  const Queue* found = pending_.find(tag);
  if (!found) return;
  const std::vector<EventRef> events = **found;
  const std::vector<int> blockers = blockers_for(tag);
  for (int blocker : blockers) {
    if (blocker_won(blocker)) {
      if (!events.empty()) cancel(tag, events.back(), callbacks);
      return;
    }
  }
  for (int blocker : blockers)
    if (blocker_pending(blocker, tag)) return;
  pending_.erase(tag);
  for (const EventRef& event : events) handle(event, callbacks);
}

}  // namespace peach::arbitration
