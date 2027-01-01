#include "document.h"

#include <algorithm>
#include <cstdlib>
#include <type_traits>

namespace peach::css {

// a compound of a selector, and the one whose element it begins on where its selector is nested
struct Compound {
  std::span<const Instruction> code;
  size_t from = 0;
  const Compound* around = nullptr;
};

namespace {

bool isSelectorContextFree(const SheetChunk& chunk, const Selector& selector, bool stripPseudo);

size_t contextFreePrefix(const SheetChunk& chunk, std::span<const Instruction> subject) {
  size_t index = 0;
  for (; index < subject.size(); ++index) {
    const auto& instruction = subject[index];
    switch (instruction.op) {
      case SelectorOp::Tag:
      case SelectorOp::Class:
      case SelectorOp::Id:
      case SelectorOp::Attribute:
      case SelectorOp::State:
      case SelectorOp::Root:
      case SelectorOp::PseudoElement:
        break;
      case SelectorOp::Logical: {
        const auto alternatives = Range{instruction.a, instruction.b}.in(chunk.selectorLists);
        for (const uint32_t id : alternatives)
          if (!isSelectorContextFree(chunk, chunk.selectors[id], false)) return index;
        break;
      }
      default:
        return index;
    }
  }
  return index;
}

bool isSelectorContextFree(const SheetChunk& chunk, const Selector& selector, bool stripPseudo) {
  if (selector.ancestors.front()) return false;
  const auto code = selector.code.in(chunk.code);
  const auto subject = stripPseudo && selector.generated != GeneratedPseudo::None && !code.empty()
    ? code.subspan(1) : code;
  return contextFreePrefix(chunk, subject) == subject.size();
}

bool isCombinator(SelectorOp op) {
  switch (op) {
    case SelectorOp::Parent: case SelectorOp::Ancestor: case SelectorOp::Previous:
    case SelectorOp::Preceding: case SelectorOp::Child: case SelectorOp::Descendant:
    case SelectorOp::Next: case SelectorOp::Following:
      return true;
    default:
      return false;
  }
}

size_t compoundEnd(std::span<const Instruction> code, size_t from) {
  while (from < code.size() && !isCombinator(code[from].op)) ++from;
  return from;
}

// the id, class or tag a compound requires
Feature compoundFeature(std::span<const Instruction> code, size_t from) {
  Feature found{};
  for (size_t index = from; index < code.size() && !isCombinator(code[index].op); ++index) {
    const auto& instruction = code[index];
    if (instruction.op == SelectorOp::Id) return {SelectorOp::Id, instruction.a};
    if (instruction.op == SelectorOp::Class && found.op != SelectorOp::Class) found = {SelectorOp::Class, instruction.a};
    if (instruction.op == SelectorOp::Tag && !found) found = {SelectorOp::Tag, instruction.a};
  }
  return found;
}

// wherever a compound matches, its element holds one of these ids, classes, attributes or tags, also where the compound names
// them in an `:is` or `:where`, as tailwind's groups do. none where it names nothing
std::vector<Feature> namedFeatures(const SheetChunk& chunk, const Compound& compound) {
  const auto& [code, from, around] = compound;
  const Feature own = compoundFeature(code, from);
  if (own && own.op != SelectorOp::Tag) return {own};
  for (size_t index = from; index < code.size() && !isCombinator(code[index].op); ++index) {
    const auto& instruction = code[index];
    if (instruction.op == SelectorOp::Attribute) return {{SelectorOp::Attribute, instruction.a}};
    if (instruction.op != SelectorOp::Logical || instruction.c) continue;
    std::vector<Feature> either;
    for (const uint32_t id : Range{instruction.a, instruction.b}.in(chunk.selectorLists)) {
      const auto named = namedFeatures(chunk, {chunk.selectors[id].code.in(chunk.code)});
      if (named.empty()) {
        either.clear();
        break;
      }
      either.insert(either.end(), named.begin(), named.end());
    }
    if (!either.empty()) return either;
  }
  if (own) return {own};
  return around ? namedFeatures(chunk, *around) : std::vector<Feature>{};
}

// the compound the subject's parent must match, past any sibling combinators
Feature siblingsParentFeature(std::span<const Instruction> code) {
  size_t at = compoundEnd(code, 0);
  while (at < code.size() &&
         (code[at].op == SelectorOp::Previous || code[at].op == SelectorOp::Preceding))
    at = compoundEnd(code, at + 1);
  return at < code.size() && code[at].op == SelectorOp::Parent ? compoundFeature(code, at + 1) : Feature{};
}

Feature directParentFeature(std::span<const Instruction> subject, size_t subjectEnd) {
  if (subjectEnd >= subject.size() || subject[subjectEnd].op != SelectorOp::Parent) return {};
  const Feature found = compoundFeature(subject, subjectEnd + 1);
  return found.op == SelectorOp::Tag ? Feature{} : found;
}

}

StyleDocument::Sheet* StyleDocument::sheet(uint32_t id) {
  const auto found = std::ranges::find(sheets_, id, &Sheet::id);
  return found == sheets_.end() ? nullptr : &*found;
}

void StyleDocument::indexFeature(ElementIndex& index, Slot slot, Feature feature, bool add) {
  const auto found = index.find(feature);
  if (found == index.end()) return;
  if (add) found->second.insert(slot);
  else {
    found->second.erase(slot);
    if (feature.op == SelectorOp::Class && found->second.empty()) index.erase(found);
  }
}

void StyleDocument::indexElement(ElementIndex& index, const Element& element, bool add) {
  const auto update = [&](Feature feature) { indexFeature(index, element.node.slot, feature, add); };
  if (element.tagKey) update({SelectorOp::Tag, element.tagKey});
  if (element.id) update({SelectorOp::Id, element.id});
  for (const Atom name : element.classes()) update({SelectorOp::Class, name});
  for (const auto& attribute : element.attributes) update({SelectorOp::Attribute, attribute.key});
  for (uint32_t state = element.state & ruleStates_; state; state &= state - 1)
    update({SelectorOp::State, state & (0u - state)});
}

void StyleDocument::populateElementIndex(ElementIndex& added) {
  if (added.empty()) return;
  // new sheets can select features on elements mounted before those sheets arrived.
  for (const auto& element : elements_)
    if (element.node) indexElement(added, element, true);
  elementsByFeature_.merge(added);
}

void StyleDocument::indexSelector(const SheetChunk& chunk, const Selector& selector,
                                  Feature subject, std::vector<Relation> route,
                                  const Compound* around) {
  const auto code = selector.code.in(chunk.code);
  Compound compound{code, 0, around};
  const auto add = [&](Feature changed) {
    auto& rules = invalidations_[changed];
    const Invalidation rule{subject, route};
    if (std::ranges::none_of(rules, [&](const Invalidation& other) { return rule.sharesSearch(other); }))
      rules.push_back(rule);
  };
  // a state or a place of the element at hand, which has to hold what its compound names. a class, id or attribute that
  // changes meanwhile has an entry of its own. rules that differ by what they name alone share their search
  const auto addTest = [&](Feature changed, Feature parent = {}) {
    auto& rules = invalidations_[changed];
    Invalidation rule{subject, route, parent, namedFeatures(chunk, compound)};
    const auto same = std::ranges::find_if(rules, [&](const Invalidation& other) { return rule.sharesSearch(other); });
    if (same == rules.end()) rules.push_back(std::move(rule));
    else if (rule.named.empty()) same->named.clear();
    else if (!same->named.empty())
      for (const Feature feature : rule.named)
        if (std::ranges::find(same->named, feature) == same->named.end()) same->named.push_back(feature);
  };
  const auto parentAtSubject = [&] { return route.empty() ? siblingsParentFeature(code) : Feature{}; };
  // transitive steps repeat the same walk when duplicated
  const auto walk = [&](Relation relation) {
    if (route.empty() || route.back() != relation) route.push_back(relation);
  };
  for (size_t at = 0; at < code.size(); ++at) {
    const auto& instruction = code[at];
    const auto op = instruction.op;
    switch (op) {
      case SelectorOp::Class:
      case SelectorOp::Id:
        add({op, instruction.a});
        break;
      case SelectorOp::Attribute:
        add({op, atoms_.folded(instruction.a)});
        break;
      case SelectorOp::State:
        for (uint32_t state = instruction.a; state; state &= state - 1)
          addTest({op, state & (0u - state)});
        break;
      case SelectorOp::Root:
      case SelectorOp::Empty:
      case SelectorOp::Edges:
        addTest({op});
        break;
      case SelectorOp::Lang:
        add({SelectorOp::Attribute, langAttribute_});
        route.push_back(Relation::Ancestor);
        add({SelectorOp::Attribute, langAttribute_});
        route.pop_back();
        break;
      case SelectorOp::Nth: {
        addTest({op}, parentAtSubject());
        const auto alternatives = Range{instruction.c, instruction.d >> 2}.in(chunk.selectorLists);
        if (alternatives.empty()) break;
        route.push_back(Relation::Peer);
        for (const uint32_t id : alternatives)
          indexSelector(chunk, chunk.selectors[id], subject, route);
        route.pop_back();
        break;
      }
      case SelectorOp::Logical:
      case SelectorOp::Has:
        for (const uint32_t id : Range{instruction.a, instruction.b}.in(chunk.selectorLists))
          indexSelector(chunk, chunk.selectors[id], subject, route,
                        op == SelectorOp::Logical ? &compound : nullptr);
        break;
      case SelectorOp::Parent:
        route.push_back(Relation::Parent);
        break;
      case SelectorOp::Ancestor:
        walk(Relation::Ancestor);
        break;
      case SelectorOp::Previous:
      case SelectorOp::Preceding:
        addTest({SelectorOp::Previous}, parentAtSubject());
        if (op == SelectorOp::Previous) route.push_back(Relation::Previous);
        else walk(Relation::Preceding);
        break;
      case SelectorOp::Child:
        add({SelectorOp::Has});
        route.push_back(Relation::Child);
        break;
      case SelectorOp::Descendant:
        add({SelectorOp::Has});
        walk(Relation::Descendant);
        add({SelectorOp::Has});
        break;
      case SelectorOp::Next:
      case SelectorOp::Following:
        route.push_back(Relation::Parent);
        add({SelectorOp::Has});
        route.pop_back();
        if (op == SelectorOp::Next) route.push_back(Relation::Next);
        else walk(Relation::Following);
        break;
      case SelectorOp::Tag:
      case SelectorOp::PseudoElement:
      case SelectorOp::Scope:
        break;
    }
    if (isCombinator(op)) compound = {code, at + 1};
  }
}

bool StyleDocument::holds(Slot slot, Feature feature) const {
  if (!feature) return true;
  const auto* element = elementAt(slot);
  if (!element) return false;
  switch (feature.op) {
    case SelectorOp::Id: return element->id == feature.atom;
    case SelectorOp::Class: return std::ranges::binary_search(element->classes(), feature.atom);
    case SelectorOp::Tag: return element->tag == (element->html ? atoms_.folded(feature.atom) : feature.atom);
    case SelectorOp::Attribute:
      return std::ranges::any_of(element->attributes, [key = atoms_.folded(feature.atom)](const auto& attribute) {
        return attribute.key == key;
      });
    default: return true;
  }
}

// stamps every element that can follow `route` to `changed`. each step visits an element
// once, however many ways lead to it, so a step is at most one pass over the document
bool StyleDocument::traceBack(Slot changed, std::span<const Relation> route) {
  if (traceStamps_.size() < elements_.size()) traceStamps_.resize(elements_.size());
  traced_.assign(1, changed);
  traceStamps_[changed] = ++traceStamp_;
  for (; !route.empty() && !traced_.empty(); route = route.first(route.size() - 1)) {
    ++traceStamp_;
    tracedNext_.clear();
    // false where an earlier walk of this step went on from, so a walk can stop there
    const auto visit = [&](Slot slot) {
      if (slot == noSlot || traceStamps_[slot] == traceStamp_) return false;
      traceStamps_[slot] = traceStamp_;
      tracedNext_.push_back(slot);
      return true;
    };
    const auto visitChildren = [&](Slot parent) {
      for (Slot slot = elements_[parent].first; slot != noSlot; slot = elements_[slot].next) visit(slot);
      for (const Node child : generatedChildren(elements_[parent].node))
        if (child) visit(child.slot);
    };
    for (const Slot slot : traced_) {
      const auto& element = elements_[slot];
      switch (route.back()) {
        case Relation::Parent:
          visitChildren(slot);
          break;
        case Relation::Ancestor: {
          size_t next = tracedNext_.size();
          visitChildren(slot);
          while (next < tracedNext_.size()) visitChildren(tracedNext_[next++]);
          break;
        }
        case Relation::Previous:
          visit(element.next);
          break;
        case Relation::Preceding:
          for (Slot at = element.next; visit(at);) at = elements_[at].next;
          break;
        case Relation::Peer:
          if (element.parent == noSlot) visit(slot);
          else if (elements_[element.parent].first == noSlot ||
              traceStamps_[elements_[element.parent].first] != traceStamp_)
            visitChildren(element.parent);
          break;
        case Relation::Child:
          visit(element.parent);
          break;
        case Relation::Descendant:
          for (Slot at = element.parent; visit(at);) at = elements_[at].parent;
          break;
        case Relation::Next:
          visit(element.previous);
          break;
        case Relation::Following:
          for (Slot at = element.previous; visit(at);) at = elements_[at].previous;
          break;
      }
    }
    traced_.swap(tracedNext_);
  }
  return !traced_.empty();
}

bool StyleDocument::reachesTraced(Slot candidate, std::span<const Relation> route) const {
  if (route.empty()) return traceStamps_[candidate] == traceStamp_;
  const auto& subject = elements_[candidate];
  const auto remaining = route.subspan(1);
  if (route.front() == Relation::Parent)
    return subject.parent != noSlot && reachesTraced(subject.parent, remaining);
  for (Slot slot = subject.parent; slot != noSlot; slot = elements_[slot].parent)
    if (reachesTraced(slot, remaining)) return true;
  return false;
}

void StyleDocument::changeFeature(Slot slot, Feature feature) {
  const auto& origin = elements_[slot];
  if (origin.parent == noSlot && origin.first == noSlot && origin.previous == noSlot &&
      origin.next == noSlot && origin.dirty && origin.rematch &&
      (generatedChildren_.empty() || !generatedChildren_.contains(slot)))
    return;
  flushSheets();
  const auto selected = invalidations_.find(feature);
  if (selected == invalidations_.end()) return;
  for (const auto& set : selected->second) {
    if (!set.named.empty() &&
        std::ranges::none_of(set.named, [&](Feature feature) { return holds(slot, feature); })) continue;
    const auto candidates = elementsByFeature_.find(set.subject);
    if (set.subject && !set.route.empty() &&
        (candidates == elementsByFeature_.end() || candidates->second.empty())) continue;
    if (set.route.empty()) {
      const bool structural = feature.op == SelectorOp::Previous || feature.op == SelectorOp::Nth;
      if ((feature.op == SelectorOp::Has || structural) && set.subject &&
          (candidates == elementsByFeature_.end() || !candidates->second.contains(slot)))
        continue;
      if (structural && !holds(elements_[slot].parent, set.parent)) continue;
      mark(slot);
      continue;
    }
    // walk from the change when the route has a fixed forward direction
    if (set.route.size() == 1) {
      const auto matches = [&](Slot candidate) {
        if (!set.subject || candidates->second.contains(candidate)) mark(candidate);
      };
      switch (set.route.front()) {
        case Relation::Previous: {
          const Slot next = elements_[slot].next;
          if (next != noSlot) matches(next);
          continue;
        }
        case Relation::Preceding:
          for (Slot next = elements_[slot].next; next != noSlot; next = elements_[next].next)
            matches(next);
          continue;
        case Relation::Parent:
          for (Slot child = elements_[slot].first; child != noSlot; child = elements_[child].next)
            matches(child);
          continue;
        case Relation::Child: {
          const Slot parent = elements_[slot].parent;
          if (parent != noSlot) matches(parent);
          continue;
        }
        case Relation::Descendant:
          for (Slot parent = elements_[slot].parent; parent != noSlot; parent = elements_[parent].parent)
            matches(parent);
          continue;
        case Relation::Next: {
          const Slot previous = elements_[slot].previous;
          if (previous != noSlot) matches(previous);
          continue;
        }
        case Relation::Following:
          for (Slot previous = elements_[slot].previous; previous != noSlot; previous = elements_[previous].previous)
            matches(previous);
          continue;
        case Relation::Peer: {
          const Slot parent = elements_[slot].parent;
          if (parent == noSlot) matches(slot);
          else
            for (Slot peer = elements_[parent].first; peer != noSlot; peer = elements_[peer].next)
              matches(peer);
          continue;
        }
        case Relation::Ancestor: {
          const auto& origin = elements_[slot];
          if (set.subject) {
            if (origin.childCount > 1 || !generatedChildren_.empty()) break;
            if (origin.first == noSlot) continue;
            if (elements_[origin.first].first != noSlot) break;
            matches(origin.first);
            continue;
          }
          for (Slot child = origin.first; child != noSlot; child = elements_[child].next)
            markSubtree(child);
          continue;
        }
      }
    }
    // walking up from each candidate is bounded by tree depth only along a single ancestor
    // chain; sibling chains, :has() steps, and nested ancestors trace back once from the change
    const std::span<const Relation> route = set.route;
    size_t upCount = 0;
    if (set.subject) {
      bool seenAncestor = false;
      for (; upCount < route.size(); ++upCount) {
        const Relation step = route[upCount];
        if (step == Relation::Parent) continue;
        if (step == Relation::Ancestor && !seenAncestor) { seenAncestor = true; continue; }
        break;
      }
    }
    const auto up = route.first(upCount);
    if (!traceBack(slot, route.subspan(upCount))) continue;
    if (up.empty()) {
      if (!set.subject) {
        for (const Slot candidate : traced_) mark(candidate);
      } else if (traced_.size() <= candidates->second.size()) {
        for (const Slot candidate : traced_)
          if (candidates->second.contains(candidate)) mark(candidate);
      } else {
        for (const Slot candidate : candidates->second)
          if (traceStamps_[candidate] == traceStamp_) mark(candidate);
      }
    } else {
      for (const Slot candidate : candidates->second)
        if (reachesTraced(candidate, up)) mark(candidate);
    }
  }
}

void StyleDocument::invalidateBucket(Feature key) {
  if (!key) {
    for (const auto& element : elements_)
      if (element.node) mark(element.node.slot);
    return;
  }
  const auto indexed = elementsByFeature_.find(key);
  if (indexed == elementsByFeature_.end()) return;
  for (const Slot slot : indexed->second) mark(slot);
}

void StyleDocument::invalidateChunk(const SheetChunk& chunk) {
  std::unordered_set<Feature, FeatureHash> keys;
  for (const auto& rule : chunk.rules) keys.insert(chunk.selectors[rule.selector].key);
  if (keys.contains({})) {
    invalidateBucket({});
    return;
  }
  for (const Feature key : keys) invalidateBucket(key);
}

std::vector<const SheetChunk*> StyleDocument::activeChunks() const {
  std::vector<const SheetChunk*> result;
  for (const auto& sheet : sheets_)
    if (sheet.enabled)
      for (const auto& chunk : sheet.chunks) result.push_back(chunk.get());
  return result;
}

void StyleDocument::invalidateSheets() {
  for (const auto& sheet : sheets_)
    if (sheet.enabled)
      for (const auto& chunk : sheet.chunks) invalidateChunk(*chunk);
}

void StyleDocument::invalidateCondition(const SheetChunk& chunk, uint32_t condition) {
  flushSheets();
  if (!condition || condition > chunk.conditions.size()) return;
  std::vector<bool> dependent(chunk.conditions.size() + 1);
  dependent[condition] = true;
  for (size_t id = condition + 1; id < dependent.size(); ++id)
    dependent[id] = dependent[chunk.conditions[id - 1].parent];
  std::unordered_set<Feature, FeatureHash> keys;
  for (const auto& rule : chunk.rules)
    if (dependent[rule.media] || dependent[rule.container])
      keys.insert(chunk.selectors[rule.selector].key);
  for (const Feature key : keys) invalidateBucket(key);
}

void StyleDocument::RuleBucket::sort() {
  static_assert(std::is_trivially_copyable_v<IndexedRule>);
  if (rules.size() > 1) {
    std::qsort(rules.data(), rules.size(), sizeof(IndexedRule), [](const void* a, const void* b) {
      const auto& l = *static_cast<const IndexedRule*>(a);
      const auto& r = *static_cast<const IndexedRule*>(b);
      if (l.generated != r.generated) return l.generated < r.generated ? -1 : 1;
      return l.cascadeRank < r.cascadeRank ? -1 : (l.cascadeRank > r.cascadeRank ? 1 : 0);
    });
  }
  ends.fill(0);
  for (const auto& entry : rules) ++ends[size_t(entry.generated)];
  for (size_t index = 1; index < ends.size(); ++index) ends[index] += ends[index - 1];
}

static constexpr uint32_t kMaxPackedLayers = 512;
static constexpr uint32_t kMaxPackedSpec = 64;
static constexpr uint32_t kMaxPackedSheets = 4096;
static constexpr uint32_t kMaxPackedRulesPerSheet = 1u << 22;

static inline uint64_t packCascadeRank(uint32_t group, uint32_t layerKey,
                                       const std::array<uint32_t, 3>& spec,
                                       uint32_t sheetRank, uint32_t ruleInSheetOrder) {
  return (uint64_t(group) << 61) |
         (uint64_t(layerKey) << 52) |
         (uint64_t(spec[0]) << 46) |
         (uint64_t(spec[1]) << 40) |
         (uint64_t(spec[2]) << 34) |
         (uint64_t(sheetRank) << 22) |
         uint64_t(ruleInSheetOrder);
}

void StyleDocument::assignCascadeRanks() {
  ranksDirty_ = false;
  packedRanks_ = false;
  const auto pairOrder = [](uint32_t first, uint32_t second) { return (uint64_t(first) << 32) | second; };
  constexpr auto lastOrigin = uint32_t(CascadeOrigin::Author);
  struct ChunkInfo {
    const SheetChunk* chunk;
    uint32_t position;
    uint64_t sheetOrder;
  };
  static_assert(std::is_trivially_copyable_v<ChunkInfo>);
  std::vector<ChunkInfo> chunkInfo;
  for (const auto& sheet : sheets_) {
    if (!sheet.enabled) continue;
    // bias signed sheet positions to preserve their order in the unsigned key.
    const auto position = uint32_t(sheet.position) ^ (1u << 31);
    for (uint32_t chunkOrder = 0; chunkOrder < sheet.chunks.size(); ++chunkOrder)
      chunkInfo.push_back({sheet.chunks[chunkOrder].get(), position, pairOrder(sheet.id, chunkOrder)});
  }
  if (chunkInfo.size() > 1) {
    std::qsort(chunkInfo.data(), chunkInfo.size(), sizeof(ChunkInfo),
               [](const void* a, const void* b) {
                 const auto l = static_cast<const ChunkInfo*>(a)->chunk;
                 const auto r = static_cast<const ChunkInfo*>(b)->chunk;
                 return l < r ? -1 : (l > r ? 1 : 0);
               });
  }
  const auto findChunk = [&](const SheetChunk* target) -> const ChunkInfo* {
    size_t lo = 0, hi = chunkInfo.size();
    while (lo < hi) {
      const size_t mid = lo + (hi - lo) / 2;
      if (chunkInfo[mid].chunk < target) lo = mid + 1;
      else hi = mid;
    }
    return lo < chunkInfo.size() && chunkInfo[lo].chunk == target ? &chunkInfo[lo] : nullptr;
  };
  struct RankedRule {
    std::array<uint64_t, 5> order;
    IndexedRule* entry;
  };
  static_assert(std::is_trivially_copyable_v<RankedRule>);
  size_t total = 0;
  for (const auto& [key, bucket] : rules_) total += bucket.rules.size();
  std::vector<RankedRule> ranked;
  ranked.reserve(total);
  for (auto& [key, bucket] : rules_) {
    for (auto& entry : bucket.rules) {
      const auto* info = findChunk(entry.chunk);
      const uint32_t position = info ? info->position : 0;
      const uint64_t sheetOrder = info ? info->sheetOrder : 0;
      const auto& rule = *entry.rule;
      const auto& specificity = entry.chunk->selectors[rule.selector].specificity;
      const auto origin = uint32_t(entry.origin);
      const auto group = rule.important ? lastOrigin + 1 + (lastOrigin - origin) : origin;
      const auto layerOrder = rule.important ? UINT32_MAX - entry.layer : entry.layer;
      const auto ruleOrder = static_cast<uint32_t>(entry.rule - entry.chunk->rules.data());
      ranked.push_back({
        {pairOrder(group, layerOrder), pairOrder(specificity[0], specificity[1]),
         pairOrder(specificity[2], position), sheetOrder, pairOrder(rule.order, ruleOrder)},
        &entry});
    }
  }
  if (ranked.size() > 1) {
    std::qsort(ranked.data(), ranked.size(), sizeof(RankedRule), [](const void* a, const void* b) {
      const auto& l = static_cast<const RankedRule*>(a)->order;
      const auto& r = static_cast<const RankedRule*>(b)->order;
      for (size_t k = 0; k < 5; ++k) {
        if (l[k] != r[k]) return l[k] < r[k] ? -1 : 1;
      }
      return 0;
    });
  }
  uint64_t rank = 0;
  for (size_t i = 0; i < ranked.size(); ++i) {
    if (i > 0 && ranked[i].order != ranked[i - 1].order) ++rank;
    ranked[i].entry->cascadeRank = rank;
  }
  for (auto& [key, bucket] : rules_) bucket.sort();
}

void StyleDocument::indexChunk(Sheet& sheet, uint32_t chunkOrder,
                               std::span<const uint32_t> layers, ElementIndex& added) {
  const auto& chunk = *sheet.chunks[chunkOrder];
  const size_t ruleCount = chunk.rules.size();
  bool ordered = true;
  for (size_t i = 1; i < ruleCount; ++i) {
    if (chunk.rules[i].order < chunk.rules[i - 1].order) {
      ordered = false;
      break;
    }
  }
  std::vector<uint64_t> perm;
  if (!ordered) {
    perm.resize(ruleCount);
    for (size_t i = 0; i < ruleCount; ++i)
      perm[i] = (uint64_t(chunk.rules[i].order) << 32) | uint32_t(i);
    if (perm.size() > 1) {
      std::qsort(perm.data(), perm.size(), sizeof(uint64_t), [](const void* a, const void* b) {
        const uint64_t l = *static_cast<const uint64_t*>(a);
        const uint64_t r = *static_cast<const uint64_t*>(b);
        return l < r ? -1 : (l > r ? 1 : 0);
      });
    }
  }
  constexpr auto lastOrigin = uint32_t(CascadeOrigin::Author);
  const auto origin = uint32_t(sheet.origin);
  std::unordered_set<uint32_t> indexed;
  for (size_t i = 0; i < ruleCount; ++i) {
    const auto& rule = chunk.rules[ordered ? i : static_cast<size_t>(perm[i] & 0xffffffffu)];
    const auto& selector = chunk.selectors[rule.selector];
    if (selector.generated != GeneratedPseudo::None) pseudoMask_ |= 1u << uint8_t(selector.generated);
    const bool generatesContent = selector.generated != GeneratedPseudo::None &&
      std::ranges::any_of(chunk.blocks[rule.block].in(chunk.declarations), [&](const Declaration& declaration) {
        return atoms_.text(declaration.name) == "content";
      });
    if (selector.generated == GeneratedPseudo::FirstLetter || (generatesContent &&
        (selector.generated == GeneratedPseudo::Before || selector.generated == GeneratedPseudo::After))) {
      const size_t gIdx = size_t(selector.generated);
      generatedMask_ |= 1u << uint8_t(gIdx);
      if (!selector.key) {
        generatedUniversal_[gIdx] = true;
      } else {
        const auto [word, bit] = generatedBloomBit(selector.key);
        generatedBloom_[gIdx][word] |= bit;
      }
    }
    const auto layer = layers[rule.layer];
    const uint32_t ruleInSheet = sheet.nextRuleOrder++;
    uint64_t cascadeRank = 0;
    if (packedRanks_) {
      const auto& spec = selector.specificity;
      if (layer < kMaxPackedLayers && spec[0] < kMaxPackedSpec && spec[1] < kMaxPackedSpec &&
          spec[2] < kMaxPackedSpec && sheet.sheetRank < kMaxPackedSheets &&
          ruleInSheet < kMaxPackedRulesPerSheet) {
        const auto group = rule.important ? lastOrigin + 1 + (lastOrigin - origin) : origin;
        const auto layerKey = rule.important ? (kMaxPackedLayers - 1) - layer : layer;
        cascadeRank = packCascadeRank(group, layerKey, spec, sheet.sheetRank, ruleInSheet);
      } else {
        packedRanks_ = false;
        ranksDirty_ = true;
      }
    }
    const auto code = selector.code.in(chunk.code);
    const auto subject = selector.generated == GeneratedPseudo::None || code.empty()
      ? code : code.subspan(1);
    bool keyOnly = false;
    if (!selector.ancestors.front()) {
      if (subject.empty()) {
        keyOnly = true;
      } else if (subject.size() == 1) {
        const auto& inst = subject.front();
        keyOnly = (inst.op == SelectorOp::Class || inst.op == SelectorOp::Id || inst.op == SelectorOp::State) &&
                  selector.key == Feature{inst.op, inst.a};
      }
    }
    const size_t prefixLen = keyOnly ? subject.size() : contextFreePrefix(chunk, subject);
    const bool contextFree = keyOnly || (!selector.ancestors.front() && prefixLen == subject.size());
    const uint16_t subjectEnd = static_cast<uint16_t>(std::min<size_t>(prefixLen, UINT16_MAX));
    const Feature parentFeature = contextFree || prefixLen > UINT16_MAX
      ? Feature{} : directParentFeature(subject, prefixLen);
    rules_[selector.key].rules.push_back({&chunk, &rule, cascadeRank, parentFeature, layer, subjectEnd, sheet.origin,
      selector.generated, generatesContent, keyOnly, contextFree});
    for (const Feature ancestor : selector.ancestors) {
      if (!ancestor) continue;
      const uint32_t h = ancestorFilterHash(ancestor);
      ancestorFeatureMask_[(h >> 6) & 15] |= uint64_t(1) << (h & 63);
    }
    if (indexed.insert(rule.selector).second) {
      if (selector.key.op == SelectorOp::State) ruleStates_ |= selector.key.atom;
      // classes are indexed at element identity changes, even before a rule reads them.
      if (selector.key && selector.key.op != SelectorOp::Class && !elementsByFeature_.contains(selector.key))
        added.try_emplace(selector.key);
      indexSelector(chunk, selector, selector.key, {});
    }
  }
}

void StyleDocument::rebuildIndex() {
  struct LayerNode {
    std::unordered_map<Atom, uint32_t> named;
    std::vector<uint32_t> children;
  };
  struct Placement {
    Sheet* sheet;
    uint32_t index;
    std::vector<uint32_t> layers;
  };
  std::vector<LayerNode> layers(rootLayers_.size());
  std::vector<Placement> placements;
  uint32_t sheetRank = 0;
  for (auto& sheet : sheets_) {
    if (!sheet.enabled) continue;
    sheet.sheetRank = sheetRank++;
    sheet.nextRuleOrder = 0;
    for (uint32_t index = 0; index < sheet.chunks.size(); ++index) {
      const auto& chunk = *sheet.chunks[index];
      auto& placement = placements.emplace_back(Placement{&sheet, index, {uint32_t(sheet.origin)}});
      for (const auto& layer : chunk.layers) {
        const uint32_t parent = placement.layers[layer.parent];
        uint32_t child = layers.size();
        if (layer.name) {
          auto& named = layers[parent].named;
          const auto [found, inserted] = named.try_emplace(layer.name, child);
          child = found->second;
        }
        if (child == layers.size()) {
          layers[parent].children.push_back(child);
          layers.emplace_back();
        }
        placement.layers.push_back(child);
      }
    }
  }
  uint32_t next = 0;
  std::vector<uint32_t> rank(layers.size());
  const auto number = [&](auto&& descend, uint32_t layer) -> void {
    for (const uint32_t child : layers[layer].children) descend(descend, child);
    rank[layer] = next++;
  };
  for (uint32_t root = 0; root < rootLayers_.size(); ++root) {
    number(number, root);
    rootLayers_[root] = rank[root];
  }
  rules_.clear();
  ruleStates_ = 0;
  ancestorFeatureMask_.fill(0);
  generatedMask_ = pseudoMask_ = 0;
  generatedBloom_ = {};
  generatedUniversal_ = {};
  invalidations_.clear();
  packedRanks_ = next < kMaxPackedLayers && sheetRank <= kMaxPackedSheets;
  ranksDirty_ = !packedRanks_;
  ElementIndex added;
  for (auto& placement : placements) {
    for (auto& layer : placement.layers) layer = rank[layer];
    indexChunk(*placement.sheet, placement.index, placement.layers, added);
  }
  if (packedRanks_) {
    for (auto& [key, bucket] : rules_) bucket.sort();
  } else {
    assignCascadeRanks();
  }
  std::erase_if(elementsByFeature_, [&](const auto& entry) {
    return entry.first.op != SelectorOp::Class && !rules_.contains(entry.first);
  });
  populateElementIndex(added);
  ++sheetRevision_;
}

bool StyleDocument::sheetOrderChanged() const {
  size_t prev = 0;
  for (const auto& entry : sheets_) {
    if (!entry.enabled) continue;
    const auto it = std::ranges::find(indexedSheetOrder_, entry.id);
    if (it == indexedSheetOrder_.end()) continue;
    const size_t pos = static_cast<size_t>(it - indexedSheetOrder_.begin());
    if (pos < prev) return true;
    prev = pos + 1;
  }
  return false;
}

void StyleDocument::flushSheets() {
  if (!indexDirty_) return;
  indexDirty_ = false;
  const bool invalidateAll = pendingInvalidateAll_ || sheetOrderChanged();
  auto pending = std::move(pendingInvalidateChunks_);
  pendingInvalidateChunks_.clear();
  pendingInvalidateAll_ = false;
  rebuildIndex();
  indexedSheetOrder_.clear();
  for (const auto& entry : sheets_)
    if (entry.enabled) indexedSheetOrder_.push_back(entry.id);
  if (invalidateAll) {
    invalidateSheets();
  } else if (!pending.empty()) {
    for (const auto& entry : sheets_)
      if (entry.enabled)
        for (const auto& chunk : entry.chunks)
          if (pending.contains(chunk->identity)) invalidateChunk(*chunk);
  }
}

bool StyleDocument::moveSheet(uint32_t id, int32_t position) {
  auto* existing = sheet(id);
  if (!existing || existing->position == position) return false;
  existing->position = position;
  indexDirty_ |= existing->enabled;
  const size_t index = static_cast<size_t>(existing - sheets_.data());
  Sheet moved = std::move(sheets_[index]);
  sheets_.erase(sheets_.begin() + static_cast<ptrdiff_t>(index));
  auto where = sheets_.begin();
  while (where != sheets_.end() &&
         (where->position < moved.position ||
          (where->position == moved.position && where->id < moved.id)))
    ++where;
  sheets_.insert(where, std::move(moved));
  return true;
}

bool StyleDocument::addSheet(uint32_t id, int32_t position, std::span<const uint8_t> bytes,
                             CascadeOrigin origin, bool completeRules) {
  if (sheet(id)) return bytes.empty() ? moveSheet(id, position) : false;
  return addSheet(id, position, loadRuleSet(bytes, atoms_), origin, completeRules);
}

bool StyleDocument::addSheet(uint32_t id, int32_t position, std::unique_ptr<SheetChunk> loaded,
                             CascadeOrigin origin, bool completeRules) {
  if (sheet(id)) return !loaded ? moveSheet(id, position) : false;
  if (!loaded) return false;
  loaded->identity = nextChunkIdentity_++;
  loaded->names.keep();
  auto where = sheets_.begin();
  while (where != sheets_.end() &&
         (where->position < position || (where->position == position && where->id < id)))
    ++where;
  auto& added = *sheets_.insert(where, Sheet{id, position, origin, true, {}});
  const bool changesLayers = !loaded->layers.empty();
  const uint64_t identity = loaded->identity;
  added.chunks.push_back(std::move(loaded));
  const auto& chunk = *added.chunks.front();
  if (sheetActivity_) sheetActivity_(sheetContext_, chunk, true);
  indexDirty_ = true;
  if (changesLayers) {
    pendingInvalidateAll_ = true;
  } else if (completeRules) {
    // an element with a class that is already defined has this rule's values
    for (const auto& rule : chunk.rules) {
      const Feature key = chunk.selectors[rule.selector].key;
      if (key.op != SelectorOp::Class || completeClasses_.insert(key.atom).second) invalidateBucket(key);
    }
  } else {
    pendingInvalidateChunks_.insert(identity);
  }
  return true;
}

bool StyleDocument::appendSheet(uint32_t id, std::span<const uint8_t> bytes) {
  if (!sheet(id)) return false;
  return appendSheet(id, loadRuleSet(bytes, atoms_));
}

bool StyleDocument::appendSheet(uint32_t id, std::unique_ptr<SheetChunk> loaded) {
  auto* owner = sheet(id);
  if (!owner || !loaded) return false;
  loaded->identity = nextChunkIdentity_++;
  loaded->names.keep();
  const auto& chunk = *loaded;
  const auto index = owner->chunks.size();
  owner->chunks.push_back(std::move(loaded));
  if (!owner->enabled) return true;
  if (sheetActivity_) sheetActivity_(sheetContext_, chunk, true);
  if (!chunk.layers.empty()) {
    indexDirty_ = true;
    pendingInvalidateAll_ = true;
    return true;
  }
  if (indexDirty_) {
    pendingInvalidateChunks_.insert(chunk.identity);
    return true;
  }
  ElementIndex added;
  indexChunk(*owner, index, std::span(&rootLayers_[size_t(owner->origin)], 1), added);
  if (!packedRanks_) ranksDirty_ = true;
  ++sheetRevision_;
  std::unordered_map<Feature, std::vector<uint32_t>, FeatureHash> touched;
  std::vector<bool> seen(chunk.selectors.size());
  for (const auto& rule : chunk.rules) {
    if (seen[rule.selector]) continue;
    seen[rule.selector] = true;
    touched[chunk.selectors[rule.selector].key].push_back(rule.selector);
  }
  populateElementIndex(added);
  for (const auto& [key, selectors] : touched) {
    if (packedRanks_ && !ranksDirty_) rules_.at(key).sort();
    const auto invalidate = [&](const Element& element) {
      if (!element.node || element.generated != GeneratedPseudo::None) return;
      for (const auto id : selectors) {
        const auto& selector = chunk.selectors[id];
        // a queued rematch will already see newly appended normal rules.
        if (selector.generated == GeneratedPseudo::None && element.dirty && element.rematch) continue;
        const auto code = selector.code.in(chunk.code);
        const auto subject = selector.generated == GeneratedPseudo::None ? code : code.subspan(1);
        if (!testCode(chunk, subject, element)) continue;
        mark(element.node.slot);
        return;
      }
    };
    if (!key) {
      for (const auto& element : elements_) invalidate(element);
    } else if (const auto found = elementsByFeature_.find(key); found != elementsByFeature_.end()) {
      for (const auto slot : found->second) invalidate(elements_[slot]);
    }
  }
  return true;
}

void StyleDocument::retireChunk(const SheetChunk& chunk) {
  for (const auto& rule : chunk.rules)
    if (const Feature key = chunk.selectors[rule.selector].key; key.op == SelectorOp::Class)
      completeClasses_.erase(key.atom);
  invalidateChunk(chunk);
}

bool StyleDocument::replaceSheet(uint32_t id, std::span<const uint8_t> bytes) {
  if (!sheet(id)) return false;
  return replaceSheet(id, loadRuleSet(bytes, atoms_));
}

bool StyleDocument::replaceSheet(uint32_t id, std::unique_ptr<SheetChunk> loaded) {
  auto* owner = sheet(id);
  if (!owner || !loaded) return false;
  loaded->identity = nextChunkIdentity_++;
  loaded->names.keep();
  bool changesLayers = !loaded->layers.empty();
  for (const auto& chunk : owner->chunks) {
    changesLayers |= !chunk->layers.empty();
    if (owner->enabled) {
      retireChunk(*chunk);
      if (sheetActivity_) sheetActivity_(sheetContext_, *chunk, false);
    }
  }
  owner->chunks.clear();
  const uint64_t identity = loaded->identity;
  owner->chunks.push_back(std::move(loaded));
  if (owner->enabled) {
    if (sheetActivity_) sheetActivity_(sheetContext_, *owner->chunks.front(), true);
    indexDirty_ = true;
    if (changesLayers) pendingInvalidateAll_ = true;
    else pendingInvalidateChunks_.insert(identity);
  }
  return true;
}

bool StyleDocument::removeSheet(uint32_t id) {
  const auto where = std::ranges::find(sheets_, id, &Sheet::id);
  if (where == sheets_.end()) return false;
  const bool enabled = where->enabled;
  bool changesLayers = false;
  if (enabled) {
    for (const auto& chunk : where->chunks) {
      changesLayers |= !chunk->layers.empty();
      retireChunk(*chunk);
      if (sheetActivity_) sheetActivity_(sheetContext_, *chunk, false);
    }
  }
  sheets_.erase(where);
  if (enabled) {
    indexDirty_ = true;
    if (changesLayers) pendingInvalidateAll_ = true;
  }
  return true;
}

bool StyleDocument::enableSheet(uint32_t id, bool enabled) {
  auto* owner = sheet(id);
  if (!owner) return false;
  if (owner->enabled == enabled) return true;
  if (!enabled)
    for (const auto& chunk : owner->chunks) retireChunk(*chunk);
  owner->enabled = enabled;
  indexDirty_ = true;
  bool changesLayers = false;
  for (const auto& chunk : owner->chunks) {
    changesLayers |= !chunk->layers.empty();
    if (enabled) pendingInvalidateChunks_.insert(chunk->identity);
    if (sheetActivity_) sheetActivity_(sheetContext_, *chunk, enabled);
  }
  if (changesLayers) pendingInvalidateAll_ = true;
  return true;
}

}
