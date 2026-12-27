#pragma once

#include "document.h"
#include "computed_style.h"
#include "query_values.h"
#include "reactive_queries.h"

namespace peach::css {

struct StyleRestyleContext {
  Node root;
  bool viewportVertical = false;
  void* data = nullptr;
  const StyleInputs* inputs = nullptr;
  void (*hints)(void*, const Element&, StyleHints&) = nullptr;
  SharedValue (*attribute)(void*, Node, ValueView) = nullptr;
  bool (*containerVertical)(void*, Node, const ComputedStyle&) = nullptr;
  void (*apply)(void*, Node, const ComputedStyle*, const ComputedStyle&,
                std::span<const Records::value_type>, const ComputedStyle* starting,
                bool ancestorHidden, bool ancestorWasHidden) = nullptr;
};

struct AnimationFrames {
  const SheetChunk* chunk = nullptr;
  std::span<const Frame> frames;
};

class StyleQueries {
 public:
  explicit StyleQueries(StyleDocument& document);
  StyleQueries(const StyleQueries&) = delete;
  StyleQueries& operator=(const StyleQueries&) = delete;

  bool synchronizeSheets(std::span<const SheetChunk* const>);
  void retire(Node);
  void setEnvironment(QueryEnvironment);
  bool hasPendingChanges() const { return queries_.hasPendingChanges(); }
  void setRootFont(double, double lineHeight, bool usesPlatform);
  bool readsContainerSize(Node) const;
  void sizeReaders(std::vector<QueryElement>& out) const { queries_.sizeReaders(out); }
  bool contentBox(Node, std::optional<QuerySize>);
  size_t restyle(ValueResolver&, const StyleRestyleContext&);
  const AtomTable& atoms() const { return document_.atoms(); }
  AnimationFrames animationFrames(std::string_view name) const;
  uint64_t animationRevision() const { return animationRevision_; }
  std::shared_ptr<const ComputedStyle> computeAnimationFrame(
      Node, ValueResolver&, std::span<const MatchedBlock>,
      const std::shared_ptr<const ComputedStyle>& base, StyleInputs) const;
  std::shared_ptr<const ComputedStyle> computePseudo(
      Node, GeneratedPseudo, StyleHints, ValueResolver&, StyleInputs, QueryReads* asked = nullptr);
  // for a pseudo-element drawn outside the page's elements: what it asks counts as asked by its element,
  // so a change of it restyles that element
  std::shared_ptr<const ComputedStyle> shownPseudo(
      Node, GeneratedPseudo, StyleHints, ValueResolver&, StyleInputs);
  bool unmeasured() const { return queries_.unmeasured(); }
  void measured() { queries_.measured(); }
  std::optional<Color> placeholderColor(Node, ValueResolver&);
  // names a slot whose platform control shows its ::placeholder or its slider's thumb, and which is still to be read
  void watchPseudo(GeneratedPseudo, uint32_t slot);
  // the watched slots a restyle reached since the last call, or nothing where any can have changed
  std::optional<std::vector<int>> takeRestyledPseudos(GeneratedPseudo);
  // moves with each restyle, those that change what a pseudo-element takes and no element's own style included
  uint64_t pseudoRevision() const { return restyles_ + pseudoRevision_; }
  std::shared_ptr<const ComputedStyle> resolveVirtualChildStyle(
      Node parent, std::string_view tag, std::string_view classes, ValueResolver&);

  SharedValue customValue(Node, std::string_view) const;
  std::optional<Color> resolveChildColor(Node, ValueView) const;
  const VariableRegistration* registration(std::string_view) const;

 private:
  struct MatchPlan {
    std::vector<MatchedBlock> candidates;
    std::vector<MatchedBlock> active;
    std::vector<uint32_t> media;
    std::vector<Node> elements;
    uint64_t mediaRevision = 0;
    bool hasContainers = false, hasStarting = false;
  };

  struct SimplePlan {
    Atom tag = 0;
    uint32_t state = 0;
    bool html = true;
    std::weak_ptr<const ClassList> classList;
    // each attribute's name with its value's id, so a plan nobody uses keeps no value
    std::vector<std::pair<Atom, uint64_t>> attributes;
    std::vector<Feature> absentAncestors;
    std::vector<Feature> absentParents;
    std::weak_ptr<MatchPlan> plan;
  };

  struct RestyleSlot {
    std::shared_ptr<MatchPlan> plan;
    Node node;
    QueryElement inheritanceParent = 0;
    const QueryValueReads* registeredValues = nullptr;
    bool dynamicReads = false;
    bool displayHidden = false, ancestorHidden = false;
    size_t member = 0;
    Slot variableScope = noSlot;
    uint64_t scopePass = 0;
    uint64_t queuedPass = 0;
  };

  struct Publication {
    std::shared_ptr<const QueryValueReads> values;
    std::vector<uint32_t> changed, containerNames;
    uint8_t axes = 0;
    double font = 0;
    bool containerChanged = false;
  };

  struct Update {
    std::shared_ptr<const ComputedStyle> previous, computed, starting, parent;
    std::shared_ptr<const InlineStyle> inlineStyle;
    StyleHints hints;
    Records changes;
    Publication publication;
    std::optional<Slot> scope;
  };

  struct InitialStyle {
    std::shared_ptr<MatchPlan> plan;
    std::weak_ptr<InlineStyle> inlineStyle;
    OwnedHints hints;
    uint64_t variableRevision = 0;
    uint32_t lastUse = 0;
    Update update;
  };

  std::shared_ptr<const QueryValueReads> valueReads(const ComputedStyle&);
  Publication preparePublication(const ComputedStyle*, const ComputedStyle&);
  void publish(Node, RestyleSlot&, const Publication&, bool vertical, QueryReads);
  void invalidateReaders();
  void indexInheritance(RestyleSlot&, QueryElement parent);
  void invalidateInherited(const Element&, const ComputedStyle* previous, bool displayChanged);
  struct QueryContext {
    Node node;
    bool viewportVertical;
    QueryReads& reads;
  };
  void configure(const QueryContext&, StyleInputs&) const;
  void detachPlan(RestyleSlot&);
  void attachPlan(Element&, RestyleSlot&, MatchAncestors&);
  std::shared_ptr<MatchPlan> planFor(Element&, MatchAncestors&);
  std::span<const MatchedBlock> activeBlocks(Node, MatchPlan&, QueryReads&);
  Slot variableScope(Slot);
  SharedValue customValueInPass(Slot, std::string_view);

  struct Chunk {
    uint32_t first;
    uint32_t count;
  };

  SharedValue customValue(QueryElement, std::string_view) const;
  QueryElement parent(QueryElement) const;
  bool hasOverride(QueryElement, std::string_view) const;
  void pseudosChanged();

  StyleDocument& document_;
  ReactiveQueries queries_;
  PropertyRegistrations registrations_;
  std::unordered_map<std::string_view, VariableRegistration> registrationValues_;
  std::unordered_map<uint64_t, Chunk> chunks_;
  std::unordered_map<std::string_view, std::vector<std::pair<const SheetChunk*, const Keyframes*>>> keyframes_;
  uint64_t animationRevision_ = 0;
  uint64_t environmentRevision_ = 0;
  uint64_t registrationRevision_ = 0;
  mutable std::string propertyText_;
  uint64_t mediaRevision_ = 1;
  uint64_t scopePass_ = 0;
  uint64_t variableRevision_ = 0;
  uint64_t initialFontMetricsRevision_ = 0;
  std::unordered_map<QueryElement, std::optional<Color>> placeholderColors_;
  struct WatchedPseudos {
    std::unordered_set<uint32_t> slots, restyled;
    bool all = true;
  };
  WatchedPseudos placeholders_, sliders_;
  WatchedPseudos& watched(GeneratedPseudo pseudo) {
    return pseudo == GeneratedPseudo::SliderThumb ? sliders_ : placeholders_;
  }
  uint64_t restyles_ = 0, pseudoRevision_ = 0;
  uint32_t initialUse_ = 0;
  uint64_t simplePlansRevision_ = 0;
  // slots fill on first use; constructing all of them up front dirtied about 1 MB per app
  std::vector<std::unique_ptr<InitialStyle>> initialStyles_;
  std::vector<RestyleSlot> restyleSlots_;
  std::vector<Node> restyleDirty_;
  std::vector<std::vector<Node>> restyleLevels_;
  std::vector<MatchedBlock> candidates_, active_;
  std::vector<Feature> absentAncestors_;
  std::vector<Feature> absentParents_;
  std::unordered_multimap<size_t, std::weak_ptr<MatchPlan>> matchPlans_;
  std::unordered_multimap<size_t, SimplePlan> simplePlans_;
  std::unordered_map<uint32_t, std::unordered_set<const MatchPlan*>> mediaPlans_;
  std::unordered_map<QueryElement, std::unordered_set<QueryElement>> inheritanceReaders_;
  std::unordered_multimap<size_t, std::weak_ptr<const QueryValueReads>> valueReads_;
};

}
