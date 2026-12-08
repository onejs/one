#include "document.h"

#include <algorithm>
#include <bit>
#include <cstdlib>
#include <functional>
#include <optional>
#include <type_traits>

namespace peach::css {
namespace {

template<class F> void eachFeature(const Element& element, F visit) {
  if (element.tagKey) visit(Feature{SelectorOp::Tag, element.tagKey});
  if (element.id) visit(Feature{SelectorOp::Id, element.id});
  for (const Atom name : element.classes()) visit(Feature{SelectorOp::Class, name});
  for (const auto& attribute : element.attributes)
    visit(Feature{SelectorOp::Attribute, attribute.key});
}

char lowerAscii(char value) {
  return value >= 'A' && value <= 'Z' ? value + ('a' - 'A') : value;
}

bool equals(std::string_view a, std::string_view b, bool folded) {
  if (!folded) return a == b;
  return std::ranges::equal(a, b, [](char l, char r) { return lowerAscii(l) == lowerAscii(r); });
}

bool defaultAttributeCase(std::string_view name) {
  constexpr std::string_view insensitive[] = {
    "accept", "accept-charset", "align", "alink", "axis", "bgcolor", "charset", "checked",
    "clear", "codetype", "color", "compact", "declare", "defer", "dir", "direction",
    "disabled", "enctype", "face", "frame", "hreflang", "http-equiv", "lang", "language",
    "link", "media", "method", "multiple", "nohref", "noresize", "noshade", "nowrap",
    "readonly", "rel", "rev", "rules", "scope", "scrolling", "selected", "shape",
    "target", "text", "type", "valign", "valuetype", "vlink",
  };
  return std::ranges::binary_search(insensitive, name);
}

}

void AncestorFilter::update(const Element& element, int step, const AncestorFeatureMask* mask) {
  eachFeature(element, [&](Feature feature) {
    const auto hash = ancestorFilterHash(feature);
    if (mask && !((*mask)[(hash >> 6) & 15] & (uint64_t(1) << (hash & 63)))) return;
    counts_[hash & 511] = static_cast<uint16_t>(counts_[hash & 511] + step);
    counts_[(hash >> 9) & 511] = static_cast<uint16_t>(counts_[(hash >> 9) & 511] + step);
  });
}

void AncestorFilter::push(const Element& element, const AncestorFeatureMask* mask) { update(element, 1, mask); }
void AncestorFilter::pop(const Element& element, const AncestorFeatureMask* mask) { update(element, -1, mask); }

bool AncestorFilter::contains(Feature feature) const {
  if (!feature) return true;
  const auto hash = ancestorFilterHash(feature);
  return counts_[hash & 511] && counts_[(hash >> 9) & 511];
}

// selectors-4 :lang(): the nearest lang attribute names the element's language,
// and a range matches it whole or as a prefix ending at a subtag, with * as any
// first subtag
bool StyleDocument::testLang(const Element& element, std::string_view ranges) const {
  Atom language = 0;
  for (const Element* at = &element; at && !language; at = elementAt(at->parent))
    language = at->attribute(langAttribute_);
  if (!language) return false;
  const auto tag = atoms_.text(language);
  while (!ranges.empty()) {
    const size_t comma = ranges.find(',');
    auto range = ranges.substr(0, comma);
    ranges = comma == std::string_view::npos ? std::string_view{} : ranges.substr(comma + 1);
    if (range.starts_with("*-")) {
      const size_t dash = tag.find('-');
      if (dash == std::string_view::npos) continue;
      range.remove_prefix(2);
      const auto rest = tag.substr(dash + 1);
      if (equals(rest.substr(0, range.size()), range, true) &&
          (rest.size() == range.size() || rest[range.size()] == '-')) return true;
      continue;
    }
    if (range == "*" ? !tag.empty() : tag.size() >= range.size() &&
        equals(tag.substr(0, range.size()), range, true) &&
        (tag.size() == range.size() || tag[range.size()] == '-')) return true;
  }
  return false;
}

bool StyleDocument::testAttribute(const Element& element, const Instruction& test) const {
  const Atom name = element.html ? atoms_.folded(test.a) : test.a;
  const Atom attribute = element.attribute(name);
  if (!attribute) return false;
  if (test.c == 0) return true;
  const auto value = atoms_.text(attribute);
  const auto expected = atoms_.text(test.b);
  const bool fold = test.d == 1 ||
    (test.d == 0 && element.html && defaultAttributeCase(atoms_.text(name)));
  if (test.c == 1) return equals(value, expected, fold);
  if (test.c == 3)
    return equals(value, expected, fold) || (value.size() > expected.size() &&
      value[expected.size()] == '-' && equals(value.substr(0, expected.size()), expected, fold));
  if (expected.empty() || expected.size() > value.size()) return false;
  if (test.c == 2) {
    constexpr std::string_view space = " \t\f\n\r";
    size_t start = value.find_first_not_of(space);
    while (start != std::string_view::npos) {
      const size_t end = value.find_first_of(space, start);
      if (equals(value.substr(start, end - start), expected, fold)) return true;
      start = value.find_first_not_of(space, end);
    }
    return false;
  }
  if (test.c == 4) return equals(value.substr(0, expected.size()), expected, fold);
  if (test.c == 5) return equals(value.substr(value.size() - expected.size()), expected, fold);
  if (!fold) return value.find(expected) != std::string_view::npos;
  return std::ranges::search(value, expected, [](char l, char r) { return lowerAscii(l) == lowerAscii(r); })
    .begin() != value.end();
}

bool StyleDocument::testSelector(const SheetChunk& chunk, uint32_t selector, const Element& element, Slot scope) const {
  return testCode(chunk, chunk.selectors[selector].code.in(chunk.code), element, scope);
}

Slot StyleDocument::nextDescendant(const Element& root, const Element& current) const {
  if (current.first != noSlot) return current.first;
  for (auto* element = &current; element != &root; element = &elements_[element->parent])
    if (element->next != noSlot) return element->next;
  return noSlot;
}

bool StyleDocument::testCode(const SheetChunk& chunk, std::span<const Instruction> code,
                             const Element& element, Slot scope) const {
  for (size_t index = 0; index < code.size(); ++index) {
    const auto& test = code[index];
    switch (test.op) {
      case SelectorOp::Tag:
        if (element.tag != (element.html ? atoms_.folded(test.a) : test.a)) return false;
        break;
      case SelectorOp::Class:
        if (!std::ranges::binary_search(element.classes(), test.a)) return false;
        break;
      case SelectorOp::Id:
        if (element.id != test.a) return false;
        break;
      case SelectorOp::Attribute:
        if (!testAttribute(element, test)) return false;
        break;
      case SelectorOp::State:
        if ((element.state & test.a) != test.a) return false;
        break;
      case SelectorOp::Root:
        if (element.parent != noSlot || (element.html && atoms_.text(element.tag) != "html"))
          return false;
        break;
      case SelectorOp::Empty:
        if (element.childCount || element.hasText) return false;
        break;
      case SelectorOp::Edges:
        if ((element.edges & test.a) != test.a) return false;
        break;
      case SelectorOp::Lang:
        if (!testLang(element, atoms_.text(test.a))) return false;
        break;
      case SelectorOp::Nth: {
        const bool reverse = test.d & 1, sameType = test.d & 2;
        const auto selectors = Range{test.c, test.d >> 2}.in(chunk.selectorLists);
        int64_t position = 1;
        const auto* parent = elementAt(element.parent);
        // the html document element has an implicit document parent
        if (!parent && (!element.html || atoms_.text(element.tag) != "html")) return false;
        if (!sameType && selectors.empty()) {
          if (parent) position = reverse ? parent->childCount - element.index + 1 : element.index;
        } else {
          const auto counted = [&](const Element& sibling) {
            return (!sameType || sibling.tag == element.tag) &&
              (selectors.empty() || std::ranges::any_of(selectors, [&](uint32_t id) {
                return testSelector(chunk, id, sibling, scope);
              }));
          };
          if (!counted(element)) return false;
          for (Slot slot = reverse ? element.next : element.previous; slot != noSlot;) {
            const auto& sibling = elements_[slot];
            position += counted(sibling);
            slot = reverse ? sibling.next : sibling.previous;
          }
        }
        const int64_t a = std::bit_cast<int32_t>(test.a);
        const int64_t difference = position - std::bit_cast<int32_t>(test.b);
        if (a ? difference % a || difference / a < 0 : difference != 0) return false;
        break;
      }
      case SelectorOp::Logical: {
        const auto alternatives = Range{test.a, test.b}.in(chunk.selectorLists);
        const bool selected = std::ranges::any_of(alternatives, [&](uint32_t id) {
          return testSelector(chunk, id, element, scope);
        });
        if (selected == bool(test.c)) return false;
        break;
      }
      case SelectorOp::Parent:
      case SelectorOp::Ancestor:
      case SelectorOp::Previous:
      case SelectorOp::Preceding: {
        const bool sibling = test.op == SelectorOp::Previous || test.op == SelectorOp::Preceding;
        const bool single = test.op == SelectorOp::Previous || test.op == SelectorOp::Parent;
        for (Slot slot = sibling ? element.previous : element.parent; slot != noSlot;) {
          const auto& related = elements_[slot];
          if (testCode(chunk, code.subspan(index + 1), related, scope)) return true;
          if (single) break;
          slot = sibling ? related.previous : related.parent;
        }
        return false;
      }
      case SelectorOp::Has:
        if (!std::ranges::any_of(Range{test.a, test.b}.in(chunk.selectorLists),
              [&](uint32_t id) { return testSelector(chunk, id, element, scope); }))
          return false;
        break;
      case SelectorOp::Child:
      case SelectorOp::Descendant:
      case SelectorOp::Next:
      case SelectorOp::Following: {
        const bool sibling = test.op == SelectorOp::Next || test.op == SelectorOp::Following;
        const bool descendant = test.op == SelectorOp::Descendant;
        const auto rest = code.subspan(index + 1);
        for (Slot slot = sibling ? element.next : element.first; slot != noSlot;) {
          const auto& related = elements_[slot];
          if (testCode(chunk, rest, related, scope)) return true;
          if (test.op == SelectorOp::Next) break;
          slot = descendant ? nextDescendant(element, related) : related.next;
        }
        return false;
      }
      case SelectorOp::Scope:
        if (scope == noSlot ? element.parent != noSlot : element.node.slot != scope) return false;
        break;
      case SelectorOp::PseudoElement:
        return false;
    }
  }
  return true;
}

void StyleDocument::select(Node node, const SheetChunk& chunk, SelectorQuery query,
                           std::vector<Node>& result) const {
  const auto* root = element(node);
  if (!root) return;
  const auto matches = [&](const Element& candidate) {
    return candidate.generated == GeneratedPseudo::None &&
      std::ranges::any_of(chunk.rules, [&](const auto& rule) {
        return testSelector(chunk, rule.selector, candidate, node.slot);
      });
  };
  if (query == SelectorQuery::Matches || query == SelectorQuery::Closest) {
    for (const auto* at = root; at; at = elementAt(at->parent)) {
      if (matches(*at)) {
        result.push_back(at->node);
        return;
      }
      if (query == SelectorQuery::Matches) return;
    }
    return;
  }
  for (Slot slot = root->first; slot != noSlot; slot = nextDescendant(*root, elements_[slot])) {
    const auto& candidate = elements_[slot];
    if (!matches(candidate)) continue;
    result.push_back(candidate.node);
    if (query == SelectorQuery::First) return;
  }
}

void StyleDocument::restyle(MatchConsumer consume, ConditionTest condition, void* context) {
  flushSheets();
  AncestorFilter filter;
  std::vector<Slot> path, next;
  std::vector<MatchedBlock> matches;
  std::vector<Node> dirty;
  takeDirty(dirty);
  for (const Node node : dirty) {
    auto* current = element(node);
    if (!current) continue;
    next.clear();
    for (Slot slot = current->parent; slot != noSlot; slot = elements_[slot].parent)
      next.push_back(slot);
    std::ranges::reverse(next);
    const auto common = std::ranges::mismatch(path, next);
    for (auto it = path.end(); it != common.in1;) filter.pop(elements_[*--it], &ancestorFeatureMask_);
    for (auto it = common.in2; it != next.end(); ++it) filter.push(elements_[*it], &ancestorFeatureMask_);
    path.swap(next);
    match(node, matches, condition, context, &filter);
#ifndef NDEBUG
    current->debugMatches.clear();
    for (const auto& block : matches)
      current->debugMatches.emplace_back(block.chunk->identity, block.index);
#endif
    consume(context, node, matches);
  }
}

#ifndef NDEBUG
Node StyleDocument::debugRestyleMismatch(ConditionTest condition, void* context) const {
  std::vector<MatchedBlock> matches;
  for (const auto& element : elements_) {
    if (!element.node) continue;
    match(element.node, matches, condition, context);
    if (!std::ranges::equal(element.debugMatches, matches, {}, std::identity{},
          [](const MatchedBlock& block) { return std::pair{block.chunk->identity, block.index}; }))
      return element.node;
  }
  return {};
}
#endif

const AncestorFilter& StyleDocument::ancestorFilter(Slot parent, MatchAncestors& cached) const {
  if (cached.filter && cached.parent == parent) return *cached.filter;
  cached.scratch.clear();
  for (Slot slot = parent; slot != noSlot; slot = elements_[slot].parent)
    cached.scratch.push_back(slot);
  std::ranges::reverse(cached.scratch);
  if (!cached.filter) {
    cached.filter.emplace();
    for (const Slot slot : cached.scratch) cached.filter->push(elements_[slot], &ancestorFeatureMask_);
  } else {
    const auto common = std::ranges::mismatch(cached.path, cached.scratch);
    for (auto it = cached.path.end(); it != common.in1;) cached.filter->pop(elements_[*--it], &ancestorFeatureMask_);
    for (auto it = common.in2; it != cached.scratch.end(); ++it) cached.filter->push(elements_[*it], &ancestorFeatureMask_);
  }
  cached.path.swap(cached.scratch);
  cached.parent = parent;
  return *cached.filter;
}

void StyleDocument::match(Node node, std::vector<MatchedBlock>& result,
                          ConditionTest condition, void* context, const AncestorFilter* ancestors) const {
  collectMatches(node, result, condition, context, ancestors, false);
}

void StyleDocument::matchCandidates(Node node, std::vector<MatchedBlock>& result, GeneratedPseudo pseudo,
                                    MatchAncestors* cached, bool* cacheable,
                                    std::vector<Feature>* absentAncestors,
                                    std::vector<Feature>* absentParents) const {
  collectMatches(node, result, nullptr, nullptr, nullptr, true, pseudo, cached, cacheable,
                 absentAncestors, absentParents);
}

void StyleDocument::matchVirtualChild(Node parent, std::string_view tag, std::string_view classes,
                                      std::vector<MatchedBlock>& result) {
  ensureIndex();
  result.clear();
  const auto* owner = element(parent);
  if (!owner) return;
  Element virtualChild;
  virtualChild.parent = parent.slot;
  virtualChild.html = true;
  if (!tag.empty()) {
    virtualChild.tag = atoms_.intern(tag);
    virtualChild.tagKey = atoms_.lower(virtualChild.tag);
  }
  size_t pos = 0;
  while (pos < classes.size()) {
    while (pos < classes.size() && (classes[pos] == ' ' || classes[pos] == '\t' ||
                                    classes[pos] == '\n' || classes[pos] == '\r')) ++pos;
    const size_t start = pos;
    while (pos < classes.size() && classes[pos] != ' ' && classes[pos] != '\t' &&
           classes[pos] != '\n' && classes[pos] != '\r') ++pos;
    if (pos > start) virtualChild.largeClasses.push_back(atoms_.intern(classes.substr(start, pos - start)));
  }
  std::ranges::sort(virtualChild.largeClasses);
  virtualChild.largeClasses.erase(
      std::unique(virtualChild.largeClasses.begin(), virtualChild.largeClasses.end()),
      virtualChild.largeClasses.end());
  collectMatchesRecord(virtualChild, parent, result, nullptr, nullptr, nullptr, true);
}

bool StyleDocument::needsGenerated(Node origin, GeneratedPseudo generated) const {
  if (!hasGeneratedRules(generated)) return false;
  const auto* record = element(origin);
  if (!record) return false;
  const size_t gIdx = size_t(generated);
  const auto& bloom = generatedBloom_[gIdx];
  const auto matches = [&](Feature key) {
    if (key) {
      const auto [word, bit] = generatedBloomBit(key);
      if (!(bloom[word] & bit)) return false;
    } else if (!generatedUniversal_[gIdx]) {
      return false;
    }
    const auto bucket = rules_.find(key);
    return bucket != rules_.end() && std::ranges::any_of(bucket->second.forPseudo(generated),
      [&](const IndexedRule& entry) {
        if (!entry.generatesContent) return false;
        const auto& selector = entry.chunk->selectors[entry.rule->selector];
        return entry.keyOnly || testCode(*entry.chunk, selector.code.in(entry.chunk->code).subspan(1), *record);
      });
  };
  if (generatedUniversal_[gIdx] && matches({})) return true;
  bool found = false;
  eachFeature(*record, [&](Feature key) { if (!found) found = matches(key); });
  for (uint32_t state = record->state; !found && state; state &= state - 1)
    found = matches({SelectorOp::State, state & (0u - state)});
  return found;
}

void StyleDocument::collectMatches(Node node, std::vector<MatchedBlock>& result, ConditionTest condition,
                                  void* context, const AncestorFilter* ancestors, bool retainConditions,
                                  GeneratedPseudo probe, MatchAncestors* cached,
                                  bool* cacheable, std::vector<Feature>* absentAncestors,
                                  std::vector<Feature>* absentParents) const {
  ensureIndex();
  result.clear();
  if (cacheable) *cacheable = true;
  if (absentAncestors) absentAncestors->clear();
  if (absentParents) absentParents->clear();
  const auto* styled = element(node);
  if (!styled) {
    if (cacheable) *cacheable = false;
    return;
  }
  const auto generated = probe != GeneratedPseudo::None ? probe : styled->generated;
  const auto* record = styled->generated == GeneratedPseudo::None ? styled : elementAt(styled->parent);
  if (!record) {
    if (cacheable) *cacheable = false;
    return;
  }
  collectMatchesRecord(*record, node, result, condition, context, ancestors, retainConditions,
                       generated, cached, cacheable, absentAncestors, absentParents);
}

void StyleDocument::collectMatchesRecord(const Element& target, Node node, std::vector<MatchedBlock>& result,
                                         ConditionTest condition, void* context,
                                         const AncestorFilter* ancestors, bool retainConditions,
                                         GeneratedPseudo generated, MatchAncestors* cached,
                                         bool* cacheable, std::vector<Feature>* absentAncestors,
                                         std::vector<Feature>* absentParents) const {
  const auto* record = &target;
  struct Cursor { const IndexedRule* at; const IndexedRule* end; };
  std::array<Cursor, 48> local;
  std::vector<Cursor> overflow;
  size_t used = 0;
  const auto add = [&](Feature key) {
    const auto located = rules_.find(key);
    if (located == rules_.end()) return;
    const auto rules = located->second.forPseudo(generated);
    if (rules.empty()) return;
    const Cursor cursor{rules.data(), rules.data() + rules.size()};
    if (used < local.size()) {
      local[used++] = cursor;
    } else {
      if (overflow.empty()) overflow.assign(local.begin(), local.end());
      overflow.push_back(cursor);
    }
  };
  add({});
  eachFeature(*record, add);
  for (uint32_t state = record->state; state; state &= state - 1)
    add({SelectorOp::State, state & (0u - state)});
  auto buckets = overflow.empty() ? std::span(local.data(), used) : std::span(overflow);
  std::optional<AncestorFilter> rebuilt;
  struct MatchedRule {
    uint64_t rank;
    const IndexedRule* entry;
  };
  std::array<MatchedRule, 64> matchedLocal;
  std::vector<MatchedRule> matchedOverflow;
  size_t matchedCount = 0;
  size_t matchedBuckets = 0;
  for (const auto& cursor : buckets) {
    bool bucketMatched = false;
    for (const IndexedRule* at = cursor.at; at != cursor.end; ++at) {
      const auto& entry = *at;
      const auto& rule = *entry.rule;
      const auto& selector = entry.chunk->selectors[rule.selector];
      if (rule.starting && !retainConditions) continue;
      if (selector.ancestors.front()) {
        if (!ancestors) {
          if (cached) {
            ancestors = &ancestorFilter(record->parent, *cached);
          } else {
            if (!rebuilt) {
              rebuilt.emplace();
              for (auto* ancestor = elementAt(record->parent); ancestor; ancestor = elementAt(ancestor->parent))
                rebuilt->push(*ancestor, &ancestorFeatureMask_);
            }
            ancestors = &*rebuilt;
          }
        }
        Feature missing{};
        for (const Feature feature : selector.ancestors) {
          if (!feature) continue;
          if (!ancestors->contains(feature)) {
            missing = feature;
            break;
          }
        }
        if (missing) {
          if (absentAncestors && cacheable && *cacheable &&
              std::ranges::find(*absentAncestors, missing) == absentAncestors->end())
            absentAncestors->push_back(missing);
          continue;
        }
      }
      if (!entry.keyOnly) {
        const auto code = selector.code.in(entry.chunk->code);
        const auto subject = generated == GeneratedPseudo::None || code.empty() ? code : code.subspan(1);
        if (entry.subjectEnd > 0 &&
            !testCode(*entry.chunk, subject.subspan(0, entry.subjectEnd), *record))
          continue;
        if (entry.parentFeature) {
          const auto* parent = elementAt(record->parent);
          const bool hasParentFeature = parent && (entry.parentFeature.op == SelectorOp::Id
              ? parent->id == entry.parentFeature.atom
              : std::ranges::binary_search(parent->classes(), entry.parentFeature.atom));
          if (!hasParentFeature) {
            if (absentParents && cacheable && *cacheable &&
                std::ranges::find(*absentParents, entry.parentFeature) == absentParents->end())
              absentParents->push_back(entry.parentFeature);
            continue;
          }
        }
        if (cacheable && !entry.contextFree) *cacheable = false;
        if (entry.subjectEnd < subject.size() &&
            !testCode(*entry.chunk, subject.subspan(entry.subjectEnd), *record))
          continue;
      } else if (cacheable && !entry.contextFree) {
        *cacheable = false;
      }
      bucketMatched = true;
      const MatchedRule hit{entry.cascadeRank, at};
      if (matchedCount < matchedLocal.size()) {
        matchedLocal[matchedCount++] = hit;
      } else {
        if (matchedOverflow.empty()) matchedOverflow.assign(matchedLocal.begin(), matchedLocal.end());
        matchedOverflow.push_back(hit);
      }
    }
    if (bucketMatched) ++matchedBuckets;
  }
  auto matched = matchedOverflow.empty() ? std::span(matchedLocal.data(), matchedCount) : std::span(matchedOverflow);
  if (matchedBuckets > 1) {
    if (matched.size() <= 32) {
      for (size_t i = 1; i < matched.size(); ++i) {
        const MatchedRule key = matched[i];
        size_t j = i;
        while (j > 0 && matched[j - 1].rank > key.rank) {
          matched[j] = matched[j - 1];
          --j;
        }
        matched[j] = key;
      }
    } else {
      static_assert(std::is_trivially_copyable_v<MatchedRule>);
      std::qsort(matched.data(), matched.size(), sizeof(MatchedRule),
                 [](const void* a, const void* b) {
                   const uint64_t l = static_cast<const MatchedRule*>(a)->rank;
                   const uint64_t r = static_cast<const MatchedRule*>(b)->rank;
                   return l < r ? -1 : (l > r ? 1 : 0);
                 });
    }
  }
  result.reserve(matched.size());
  for (const MatchedRule& hit : matched) {
    const auto& entry = *hit.entry;
    const auto& rule = *entry.rule;
    if (!retainConditions && (rule.media || rule.container) &&
        (!condition || !condition(context, {*entry.chunk, rule, node}))) continue;
    result.push_back({entry.chunk, rule.block, retainConditions ? rule.media : 0,
                      retainConditions ? rule.container : 0, rule.starting,
                      {entry.layer, entry.origin, bool(rule.important), false}});
  }
}

}
