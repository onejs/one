#pragma once

#include <deque>

#include "rule_set.h"
#include "value_inline.h"
#include <algorithm>
#include <functional>
#include <optional>
#include <unordered_set>
#include <utility>

namespace peach::css {

struct ComputedStyle;

struct Node {
  Slot slot = noSlot;
  uint32_t generation = 0;

  bool operator==(const Node&) const = default;
  explicit operator bool() const { return slot != noSlot; }
};

enum State : uint32_t {
  Hover = 1u << 0, Active = 1u << 1, Focus = 1u << 2, FocusVisible = 1u << 3,
  FocusWithin = 1u << 4, Disabled = 1u << 5, Enabled = 1u << 6, Checked = 1u << 7,
  Open = 1u << 8, Required = 1u << 9, Optional = 1u << 10, ReadOnly = 1u << 11,
  ReadWrite = 1u << 12, Link = 1u << 13, AnyLink = 1u << 14, Indeterminate = 1u << 15,
  PlaceholderShown = 1u << 16, PopoverOpen = 1u << 17, Modal = 1u << 18,
};
static_assert(Modal << 1 == kStateEnd);

// one entry for each distinct key, shared by whoever holds it and gone with the last of them. an id
// is never given twice, so a cache can keep the id without keeping the key.
template<class Key, class View, class Hash, class Equal>
class SharedEntries {
 public:
  struct Entry {
    Key key;
    uint64_t id;
  };
  using Handle = std::shared_ptr<const Entry>;

  SharedEntries() = default;
  SharedEntries(const SharedEntries&) = delete;
  SharedEntries& operator=(const SharedEntries&) = delete;

  Handle share(View key) {
    if (const auto found = entries_.find(key); found != entries_.end()) return found->second.lock();
    Handle entry(new Entry{Key(key.begin(), key.end()), ++lastId_}, [this](const Entry* unused) {
      entries_.erase(View(unused->key));
      delete unused;
    });
    entries_.emplace(View(entry->key), entry);
    return entry;
  }

 private:
  std::unordered_map<View, std::weak_ptr<const Entry>, Hash, Equal> entries_;
  uint64_t lastId_ = 0;
};

using AttributeValues = SharedEntries<std::string, std::string_view, std::hash<std::string_view>, std::equal_to<>>;

struct Attribute {
  Atom name, key;
  AttributeValues::Handle value;

  std::string_view text() const { return value->key; }
  bool operator==(const Attribute&) const = default;
};

struct AttributesHash {
  size_t operator()(std::span<const Attribute> attributes) const {
    size_t hash = attributes.size();
    for (const auto& attribute : attributes)
      hash = (hash * 31 + attribute.name) * 31 + size_t(attribute.value->id);
    return hash;
  }
};

struct AttributesEqual {
  bool operator()(std::span<const Attribute> left, std::span<const Attribute> right) const {
    return std::ranges::equal(left, right);
  }
};

using SvgPresentations =
    SharedEntries<std::vector<Attribute>, std::span<const Attribute>, AttributesHash, AttributesEqual>;

struct AttributeChange {
  std::string_view name;
  std::string_view value;
  bool remove = false;
};

// the names in a class, held for the elements that share its text
struct ClassList {
  ClassList(AtomTable& atoms, std::string_view text);
  ~ClassList();
  ClassList(const ClassList&) = delete;
  ClassList& operator=(const ClassList&) = delete;

  AtomTable& atoms;
  std::vector<Atom> names;
};

struct Element {
  Node node;
  Atom tag = 0, tagKey = 0;
  HeldAtom id;
  std::shared_ptr<const ClassList> classList;
  std::vector<Attribute> attributes;
  std::shared_ptr<InlineStyle> inlineStyle;
  std::shared_ptr<const ComputedStyle> computed;
  Slot parent = noSlot, previous = noSlot, next = noSlot;
  Slot first = noSlot, last = noSlot;
  uint32_t state = 0, stateSet = 0, stateClear = 0;
  uint32_t index = 0, childCount = 0, depth = 0;
  SvgPresentations::Handle svgPresentation;
  std::optional<bool> textValueEmpty;
  bool html = true, hasText = false, dirty = false, rematch = true;
  bool generatedDirty = false;
  bool retiring = false;
  GeneratedPseudo generated = GeneratedPseudo::None;
  uint8_t edges = 0;
  bool contentEditable = false;
#ifndef NDEBUG
  std::vector<std::pair<uint64_t, uint32_t>> debugMatches;
#endif

  std::span<const Atom> classes() const;
  std::optional<std::string_view> attribute(Atom name) const;
};

inline uint32_t ancestorFilterHash(Feature feature) {
  uint32_t hash = (feature.atom * 0x9e3779b9u) ^ (uint8_t(feature.op) * 0x85ebca6bu);
  hash ^= hash >> 15;
  return hash * 0xc2b2ae35u;
}

using AncestorFeatureMask = std::array<uint64_t, 16>;

class AncestorFilter {
public:
  bool contains(Feature feature) const {
    if (!feature) return true;
    const auto hash = ancestorFilterHash(feature);
    return counts_[hash & 511] && counts_[(hash >> 9) & 511];
  }
  void push(const Element& element, const AncestorFeatureMask* mask = nullptr);
  void pop(const Element& element, const AncestorFeatureMask* mask = nullptr);

private:
  void update(const Element& element, int step, const AncestorFeatureMask* mask);
  std::array<uint16_t, 512> counts_{};
};

struct MatchAncestors {
  Slot parent = noSlot;
  std::optional<AncestorFilter> filter;
  std::vector<Slot> path;
  std::vector<Slot> scratch;
};

struct RuleMatch {
  const SheetChunk& chunk;
  const Rule& rule;
  Node node;
};

enum class SelectorQuery { Matches, Closest, First, All };

using ConditionTest = bool (*)(void* context, RuleMatch match);
using MatchConsumer = void (*)(void* context, Node node, std::span<const MatchedBlock> blocks);
using SheetActivity = void (*)(void* context, const SheetChunk& chunk, bool active);

struct Compound;

class StyleDocument {
public:
  explicit StyleDocument(SheetActivity activity = nullptr, void* context = nullptr)
    : sheetActivity_(activity), sheetContext_(context) {}
  StyleDocument(const StyleDocument&) = delete;
  StyleDocument& operator=(const StyleDocument&) = delete;

  AtomTable& atoms() { return atoms_; }
  const AtomTable& atoms() const { return atoms_; }
  bool isRnTag(Atom tag) const { return tag == rnTag_; }
  Element* element(Node node);
  const Element* element(Node node) const;
  const Element* elementAt(Slot slot) const;

  void adopt(Node node, std::string_view tag, bool html = true);
  void adoptGenerated(Node node, Node origin, GeneratedPseudo);
  std::span<const Node> generatedChildren(Node origin) const;
  std::vector<Node> takeGeneratedDirty();
  bool needsGenerated(Node origin, GeneratedPseudo) const;
  bool hasGeneratedRules(GeneratedPseudo pseudo) const {
    ensureIndex();
    return generatedMask_ & (1u << uint8_t(pseudo));
  }
  // whether a sheet has any rule for this pseudo-element, of any element
  bool hasPseudoRules(GeneratedPseudo pseudo) const {
    ensureIndex();
    return pseudoMask_ & (1u << uint8_t(pseudo));
  }
  std::string_view placeholder(Node origin) const;
  // an input button's label, which html draws from its value; empty elsewhere
  std::string_view buttonLabel(const Element&) const;
  bool isButton(const Element&) const;
  bool isOption(const Element& element) const;
  bool isInputButton(const Element&) const;
  void retire(Node node);
  void retireBatch(std::span<Node> nodes);
  void children(Node parent, std::span<const Node> children, bool hasText);
  void identity(Node node, std::optional<std::string_view> id,
                std::optional<std::string_view> className);
  void attributes(Node node, std::span<const AttributeChange> changes);
  void inlineStyle(Node node, std::span<const InlineDeclaration>, uint32_t retained = 0);
  void state(Node node, uint32_t set, uint32_t clear);
  // goes up as an element comes to match :disabled or no longer does
  uint64_t disabledRevision() const { return disabledRevision_; }
  bool textValueEmpty(Node node, std::optional<bool> empty);
  void hover(Node target);
  void active(Node target);
  void focus(Node target, bool visible);
  void clearInteractionInSubtree(Slot root);

  bool addSheet(uint32_t id, int32_t position, std::span<const uint8_t> bytes,
                CascadeOrigin origin = CascadeOrigin::Author, bool completeRules = false);
  bool addSheet(uint32_t id, int32_t position, std::unique_ptr<SheetChunk> loaded,
                CascadeOrigin origin = CascadeOrigin::Author, bool completeRules = false);
  bool moveSheet(uint32_t id, int32_t position);
  bool replaceSheet(uint32_t id, std::span<const uint8_t> bytes);
  bool replaceSheet(uint32_t id, std::unique_ptr<SheetChunk> loaded);
  bool appendSheet(uint32_t id, std::span<const uint8_t> bytes);
  bool appendSheet(uint32_t id, std::unique_ptr<SheetChunk> loaded);
  bool removeSheet(uint32_t id);
  bool enableSheet(uint32_t id, bool enabled);
  void flushSheets();
  uint64_t sheetRevision() const { ensureIndex(); return sheetRevision_; }
  std::vector<const SheetChunk*> activeChunks() const;

  void invalidate(Node node, bool rematch = true);
  void fontMetricsChanged();
  uint64_t fontMetricsRevision() const { return fontMetricsRevision_; }
  void invalidateCondition(const SheetChunk& chunk, uint32_t condition);
  bool hasPendingRestyle() const { return indexDirty_ || !dirty_.empty() || !generatedDirty_.empty(); }
  void takeDirty(std::vector<Node>& result, bool parentFirst = true);
  void restyle(MatchConsumer consume, ConditionTest condition, void* context);
  void match(Node node, std::vector<MatchedBlock>& result, ConditionTest condition = nullptr,
             void* context = nullptr, const AncestorFilter* ancestors = nullptr) const;
  void select(Node, const SheetChunk&, SelectorQuery, std::vector<Node>&) const;
  const AncestorFilter& ancestorFilter(Slot parent, MatchAncestors& cached) const;
  void matchCandidates(Node node, std::vector<MatchedBlock>& result,
                       GeneratedPseudo pseudo = GeneratedPseudo::None, MatchAncestors* = nullptr,
                       bool* cacheable = nullptr, std::vector<Feature>* absentAncestors = nullptr,
                       std::vector<Feature>* absentParents = nullptr) const;
  void matchVirtualChild(Node parent, std::string_view tag, std::string_view classes,
                         std::vector<MatchedBlock>& result);
#ifndef NDEBUG
  // the verification condition callback must evaluate without recording dependencies.
  Node debugRestyleMismatch(ConditionTest condition = nullptr, void* context = nullptr) const;
#endif

private:
  InlineStyleCache inlineStyles_;
  ValueTokens inlineTokens_;

  enum class Relation : uint8_t {
    Parent, Ancestor, Previous, Preceding, Peer, Child, Descendant, Next, Following,
  };
  struct Invalidation {
    Feature subject;
    std::vector<Relation> route;
    // a sibling or positional change re-matches only elements with this parent
    Feature parent{};
    // a changed state or place re-matches only for an element that holds one of these, or for any where there are none
    std::vector<Feature> named{};

    bool sharesSearch(const Invalidation& other) const {
      return subject == other.subject && route == other.route && parent == other.parent;
    }
  };

  struct Sheet {
    uint32_t id;
    int32_t position;
    CascadeOrigin origin;
    bool enabled = true;
    std::vector<std::unique_ptr<SheetChunk>> chunks;
    uint32_t sheetRank = 0;
    uint32_t nextRuleOrder = 0;
  };

  struct IndexedRule {
    const SheetChunk* chunk;
    const Rule* rule;
    uint64_t cascadeRank;
    Feature parentFeature;
    uint32_t layer;
    uint16_t subjectEnd;
    CascadeOrigin origin;
    GeneratedPseudo generated;
    bool generatesContent;
    bool keyOnly;
    bool contextFree;
  };

  struct RuleBucket {
    std::vector<IndexedRule> rules;
    std::array<uint32_t, size_t(GeneratedPseudo::Count)> ends{};

    void sort();
    std::span<const IndexedRule> forPseudo(GeneratedPseudo generated) const {
      const size_t index = size_t(generated);
      const size_t begin = index ? ends[index - 1] : 0;
      return std::span(rules).subspan(begin, ends[index] - begin);
    }
  };
  class SlotSet {
  public:
    static constexpr Slot kEmpty = UINT32_MAX;
    static constexpr Slot kDeleted = UINT32_MAX - 1;

    struct Iterator {
      const Slot* at;
      const Slot* end;
      void skip() { while (at != end && *at >= kDeleted) ++at; }
      Slot operator*() const { return *at; }
      Iterator& operator++() { ++at; skip(); return *this; }
      bool operator!=(const Iterator& other) const { return at != other.at; }
    };

    bool empty() const { return count_ == 0; }
    size_t size() const { return count_; }
    Iterator begin() const {
      Iterator it{table_.data(), table_.data() + table_.size()};
      it.skip();
      return it;
    }
    Iterator end() const { return {table_.data() + table_.size(), table_.data() + table_.size()}; }

    bool contains(Slot slot) const {
      if (!count_) return false;
      const size_t mask = table_.size() - 1;
      for (size_t i = hash(slot) & mask;; i = (i + 1) & mask) {
        const Slot cur = table_[i];
        if (cur == slot) return true;
        if (cur == kEmpty) return false;
      }
    }

    void insert(Slot slot) {
      if (table_.empty() || (count_ + tombstones_ + 1) * 10 >= table_.size() * 7)
        rehash(table_.empty() ? 8 : (count_ * 2 >= table_.size() ? table_.size() * 2 : table_.size()));
      const size_t mask = table_.size() - 1;
      size_t firstDeleted = table_.size();
      for (size_t i = hash(slot) & mask;; i = (i + 1) & mask) {
        const Slot cur = table_[i];
        if (cur == slot) return;
        if (cur == kDeleted && firstDeleted == table_.size()) {
          firstDeleted = i;
        } else if (cur == kEmpty) {
          if (firstDeleted != table_.size()) {
            table_[firstDeleted] = slot;
            --tombstones_;
          } else {
            table_[i] = slot;
          }
          ++count_;
          return;
        }
      }
    }

    void erase(Slot slot) {
      if (!count_) return;
      const size_t mask = table_.size() - 1;
      for (size_t i = hash(slot) & mask;; i = (i + 1) & mask) {
        const Slot cur = table_[i];
        if (cur == kEmpty) return;
        if (cur == slot) {
          table_[i] = kDeleted;
          --count_;
          ++tombstones_;
          return;
        }
      }
    }

  private:
    static uint32_t hash(Slot s) {
      s ^= s >> 16;
      return s * 0x45d9f3bu;
    }

    void rehash(size_t capacity) {
      std::vector<Slot> next(capacity, kEmpty);
      const size_t mask = capacity - 1;
      for (const Slot s : table_) {
        if (s >= kDeleted) continue;
        size_t i = hash(s) & mask;
        while (next[i] != kEmpty) i = (i + 1) & mask;
        next[i] = s;
      }
      table_.swap(next);
      tombstones_ = 0;
    }

    std::vector<Slot> table_;
    uint32_t count_ = 0;
    uint32_t tombstones_ = 0;
  };
  using ElementIndex = std::unordered_map<Feature, SlotSet, FeatureHash>;

  bool testSelector(const SheetChunk& chunk, uint32_t selector, const Element& element, Slot scope = noSlot) const;
  bool testCode(const SheetChunk& chunk, std::span<const Instruction> code,
                const Element& element, Slot scope = noSlot) const;
  bool testAttribute(const Element& element, const Instruction& test) const;
  bool testLang(const Element& element, std::string_view ranges) const;
  Slot nextDescendant(const Element& root, const Element& current) const;
  void ensureIndex() const {
    if (indexDirty_) const_cast<StyleDocument*>(this)->flushSheets();
    else if (ranksDirty_) const_cast<StyleDocument*>(this)->assignCascadeRanks();
  }
  bool sheetOrderChanged() const;
  void rebuildIndex();
  void assignCascadeRanks();
  void indexChunk(Sheet& sheet, uint32_t chunkOrder, std::span<const uint32_t> layers,
                  ElementIndex& added);
  Sheet* sheet(uint32_t id);
  void invalidateSheets();
  void indexSelector(const SheetChunk& chunk, const Selector& selector, Feature subject,
                     std::vector<Relation> route, const Compound* around = nullptr);
  void populateElementIndex(ElementIndex& added);
  void indexElement(ElementIndex& index, const Element& element, bool add);
  static void indexFeature(ElementIndex& index, Slot slot, Feature feature, bool add);
  void changeFeature(Slot slot, Feature feature);
  void invalidateChunk(const SheetChunk& chunk);
  void retireChunk(const SheetChunk& chunk);
  void invalidateBucket(Feature key);
  bool traceBack(Slot changed, std::span<const Relation> route);
  bool reachesTraced(Slot candidate, std::span<const Relation> route) const;
  bool holds(Slot slot, Feature feature) const;
  void mark(Slot slot, bool rematch = true);
  void collectMatches(Node, std::vector<MatchedBlock>&, ConditionTest, void*, const AncestorFilter*, bool,
                      GeneratedPseudo = GeneratedPseudo::None,
                      MatchAncestors* = nullptr, bool* cacheable = nullptr,
                      std::vector<Feature>* absentAncestors = nullptr,
                      std::vector<Feature>* absentParents = nullptr) const;
  void collectMatchesRecord(const Element& record, Node node, std::vector<MatchedBlock>&,
                            ConditionTest, void*, const AncestorFilter*, bool,
                            GeneratedPseudo = GeneratedPseudo::None,
                            MatchAncestors* = nullptr, bool* cacheable = nullptr,
                            std::vector<Feature>* absentAncestors = nullptr,
                            std::vector<Feature>* absentParents = nullptr) const;
  void markSubtree(Slot slot);
  void refreshState(Element& element);
  void refreshStateSubtree(Slot slot);
  void setState(Element& element, uint32_t state);
  void updateChain(std::vector<Node>& chain, Node target, uint32_t bit);
  bool discardDetached(std::span<const Node> nodes);
  std::shared_ptr<const ClassList> classListOf(const Element& element);
  std::vector<Node> childNodes(const Element& parent) const;

  SheetActivity sheetActivity_;
  void* sheetContext_;
  std::array<uint32_t, 3> rootLayers_{};
  uint64_t nextChunkIdentity_ = 1;
  // the classes live complete-rule sheets define, each by rules that never vary
  std::unordered_set<Atom> completeClasses_;
  uint64_t sheetRevision_ = 0;
  uint64_t fontMetricsRevision_ = 0;
  AtomTable atoms_;
  const Atom placeholderAttribute_ = atoms_.intern("placeholder");
  const Atom valueAttribute_ = atoms_.intern("value");
  const Atom langAttribute_ = atoms_.intern("lang");
  const Atom classAttribute_ = atoms_.intern("class");
  const Atom rnTag_ = atoms_.intern("#rn");
  struct ChildScratch {
    std::vector<Slot> seen, attached, edgeChanges;
  };
  std::deque<ChildScratch> childScratch_;
  size_t childScratchDepth_ = 0;
  bool hasInheritedState_ = false;
  uint64_t disabledRevision_ = 0;
  const Atom typeAttribute_ = atoms_.intern("type");
  const Atom labelAttribute_ = atoms_.intern("label");
  const Atom editableAttribute_ = atoms_.intern("contenteditable");
  // the elements below hold entries of all three, so these outlive them
  AttributeValues attributeValues_;
  // by the id of the class's text, which spares hashing the text again
  std::unordered_map<uint64_t, std::weak_ptr<const ClassList>> classLists_;
  // distinct svg presentation attribute sets, whose ids style caches key on
  SvgPresentations svgPresentations_;
  std::vector<Element> elements_;
  std::vector<Slot> dirty_;
  std::vector<Node> generatedDirty_;
  std::unordered_map<Slot, std::array<Node, size_t(GeneratedPseudo::Count) - 1>> generatedChildren_;
  static std::pair<size_t, uint64_t> generatedBloomBit(Feature key) {
    uint64_t h = FeatureHash{}(key) * 0x9e3779b97f4a7c15ull;
    h ^= h >> 32;
    return {(h >> 6) & 3, uint64_t(1) << (h & 63)};
  }
  uint8_t generatedMask_ = 0, pseudoMask_ = 0;
  std::array<std::array<uint64_t, 4>, size_t(GeneratedPseudo::Count)> generatedBloom_{};
  std::array<bool, size_t(GeneratedPseudo::Count)> generatedUniversal_{};
  bool indexDirty_ = false;
  bool ranksDirty_ = false;
  bool packedRanks_ = true;
  bool pendingInvalidateAll_ = false;
  std::unordered_set<uint64_t> pendingInvalidateChunks_;
  std::vector<uint32_t> indexedSheetOrder_;
  std::vector<Sheet> sheets_;
  std::unordered_map<Feature, RuleBucket, FeatureHash> rules_;
  uint32_t ruleStates_ = 0;
  AncestorFeatureMask ancestorFeatureMask_{};
  ElementIndex elementsByFeature_;
  std::unordered_map<Feature, std::vector<Invalidation>, FeatureHash> invalidations_;
  // the elements the last traceBack found hold its stamp
  std::vector<uint64_t> traceStamps_;
  uint64_t traceStamp_ = 0;
  std::vector<Slot> traced_, tracedNext_;
  Node hover_, active_, focus_;
  std::vector<Node> hoverChain_, activeChain_, focusChain_;
};

}
