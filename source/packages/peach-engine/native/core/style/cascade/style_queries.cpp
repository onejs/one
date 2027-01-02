#include "style_queries.h"
#include "value_registrations.h"
#include "../peach_core_closure_fields.h"

#include <algorithm>
#include <array>
#include <utility>

namespace peach::css {
namespace {

QueryElement key(Node node) {
  return node ? (uint64_t(node.generation) << 32) | (uint64_t(node.slot) + 1) : 0;
}

Node asNode(QueryElement element) {
  return {queryElementSlot(element), uint32_t(element >> 32)};
}

void hashPart(size_t& hash, size_t part) {
  hash ^= part + size_t(0x9e3779b97f4a7c15ull) + (hash << 6) + (hash >> 2);
}

// css-env-1 safe area, virtual keyboard and window controls overlay insets in css pixels
SharedValue environmentValue(const QueryEnvironment& environment, ValueView name) {
  if (name.size() != 1) return {};
  const std::string_view variable = name.front().text;
  const auto& safe = environment.safeArea;
  const auto& keyboard = environment.keyboard;
  const auto& titlebar = environment.titlebar;
  // titlebar-area-* exist only while a window controls overlay is shown, so fallbacks apply
  if (variable.starts_with("titlebar-area-") && !(titlebar[2] > 0)) return {};
  const std::pair<std::string_view, double> values[]{
    {"titlebar-area-x", titlebar[0]}, {"titlebar-area-y", titlebar[1]},
    {"titlebar-area-width", titlebar[2]}, {"titlebar-area-height", titlebar[3]},
    {"safe-area-inset-top", safe[0]}, {"safe-area-inset-right", safe[1]},
    {"safe-area-inset-bottom", safe[2]}, {"safe-area-inset-left", safe[3]},
    {"keyboard-inset-top", keyboard[0]}, {"keyboard-inset-right", keyboard[1]},
    {"keyboard-inset-bottom", keyboard[2]}, {"keyboard-inset-left", keyboard[3]},
    {"keyboard-inset-width", keyboard[4]}, {"keyboard-inset-height", keyboard[5]},
  };
  for (const auto& [known, value] : values)
    if (variable == known)
      return std::make_shared<ValueTokens>(ValueTokens{{ValueTokenKind::Dimension, "px", value}});
  return {};
}

bool defines(const ComputedStyle* css, std::string_view name) {
  return css && !css->variableOverrides.empty() &&
         std::ranges::binary_search(css->variableOverrides, name);
}

SharedValue overrideValue(const ComputedStyle& style, std::string_view name, bool inherits) {
  return (inherits ? style.variables->inheritedValue(name) : style.variables->localValue(name))
    .value_or(nullptr);
}

bool sameValue(const SharedValue& a, const SharedValue& b) {
  return a == b || (a && b && *a == *b);
}

}

StyleQueries::StyleQueries(StyleDocument& document)
  : document_(document), queries_(QueryTree{
      this,
      [](const void* data, QueryElement element) {
        return static_cast<const StyleQueries*>(data)->parent(element);
      },
      [](const void* data, QueryElement element, uint32_t name) {
        const auto& css = *static_cast<const StyleQueries*>(data);
        return css.hasOverride(element, css.document_.atoms().text(name));
      },
      [](const void* data, uint32_t name) {
        return static_cast<const StyleQueries*>(data)->registrations_.inherits(name);
      },
      [](const void* data, QueryElement element, uint32_t name) -> std::optional<std::string_view> {
        const auto& css = *static_cast<const StyleQueries*>(data);
        const auto actual = css.customValue(element, css.document_.atoms().text(name));
        if (!actual) return std::nullopt;
        css.propertyText_ = serializeValue(trimValue(*actual));
        return css.propertyText_;
      },
      [](const void* data, uint32_t name) {
        return static_cast<const StyleQueries*>(data)->document_.atoms().text(name);
      },
      [](const void* data, QueryElement element, uint32_t name) {
        const auto& css = *static_cast<const StyleQueries*>(data);
        const auto property = css.document_.atoms().text(name);
        return stylePropertySet(css.customValue(element, property), css.registration(property));
      },
    }) {}

bool StyleQueries::synchronizeSheets(std::span<const SheetChunk* const> activeChunks) {
  keyframes_.clear();
  ++animationRevision_;
  std::unordered_map<uint64_t, Chunk> next;
  std::vector<const SheetChunk*> newQueries;
  std::vector<PropertyRegistration> registrations;
  std::unordered_map<uint32_t, SharedValue> initialValues;
  auto& atoms = document_.atoms();
  next.reserve(activeChunks.size());
  for (const auto* chunk : activeChunks) {
    for (const auto& keyframes : chunk->keyframes)
      keyframes_[atoms.text(keyframes.name)].emplace_back(chunk, &keyframes);
    const auto existing = chunks_.find(chunk->identity);
    if (existing != chunks_.end()) {
      next.emplace(chunk->identity, existing->second);
    } else newQueries.push_back(chunk);
    for (const auto& registration : chunk->registrations) {
      uint32_t initial = 0;
      if (registration.hasInitial) {
        auto value = valueFromRuleTokens(registration.initial.in(chunk->tokens), atoms);
        if (!value) return false;
        initial = atoms.intern(serializeValue(*value));
        initialValues.insert_or_assign(registration.name, std::make_shared<const ValueTokens>(std::move(*value)));
      }
      registrations.push_back({registration.name, registration.inherits, initial, registration.alternatives});
    }
  }

  for (const auto& [identity, chunk] : chunks_)
    if (!next.contains(identity)) queries_.removeRules(chunk.first, chunk.count);
  for (const auto* sheet : newQueries) {
    const auto count = uint32_t(sheet->queries.size());
    const auto first = queries_.addRules(sheet->queries);
    next.emplace(sheet->identity, Chunk{first, count});
  }
  chunks_ = std::move(next);
  matchPlans_.clear();
  simplePlans_.clear();
  retainedSimplePlans_ = 0;
  initialStyles_.clear();
  dropPlaceholderColors();

  const auto changed = registrations_.replace(registrations);
  if (!changed.empty()) {
    ++registrationRevision_;
    ++variableRevision_;
    for (auto name : changed) {
      const auto* definition = registrations_.find(name);
      const auto text = atoms.text(name);
      if (!definition) {
        registrationValues_.erase(text);
        continue;
      }
      auto initial = definition->initial ? initialValues.at(name) : nullptr;
      registrationValues_.insert_or_assign(text, valueRegistration(*definition, std::move(initial)));
    }
    queries_.propertyRegistrationsChanged(changed);
  }
  return true;
}

void StyleQueries::configure(const QueryContext& context, StyleInputs& inputs) const {
  const auto& environment = queries_.environment();
  inputs.query = environment;
  inputs.dark = environment.dark;
  inputs.lengths.rootFontSize = environment.rootFont;
  inputs.lengths.rootLineHeight = environment.rootLineHeight;
  inputs.lengths.resolution = environment.resolution;
  inputs.lengths.viewportWidth = environment.viewport ? std::optional{environment.viewport->width} : std::nullopt;
  inputs.lengths.viewportHeight = environment.viewport ? std::optional{environment.viewport->height} : std::nullopt;
  inputs.environmentRevision = environmentRevision_;
  inputs.registrationRevision = registrationRevision_;
  inputs.fontMetricsRevision = document_.fontMetricsRevision();
  inputs.registration = [this](std::string_view name) { return registration(name); };
  inputs.functions.parentVariable = [this, &context](std::string_view name) {
    return customValue(parent(key(context.node)), name);
  };
  inputs.functions.environment = [this](ValueView name) { return environmentValue(queries_.environment(), name); };
  inputs.lengths.containerSize = [this, &context](ContainerAxis axis) {
    constexpr QueryAxis axes[]{QueryWidth, QueryHeight, QueryInline, QueryBlock};
    return queries_.containerSize(key(context.node), axes[static_cast<size_t>(axis)], context.viewportVertical,
                                  context.reads);
  };
}

AnimationFrames StyleQueries::animationFrames(std::string_view name) const {
  const auto found = keyframes_.find(name);
  if (found == keyframes_.end()) return {};
  AnimationFrames layered;
  for (auto it = found->second.rbegin(); it != found->second.rend(); ++it) {
    const auto& [chunk, rule] = *it;
    if (rule->media && !queries_.matchesMedia(chunks_.at(chunk->identity).first + rule->media - 1)) continue;
    auto frames = AnimationFrames{chunk, rule->frames.in(chunk->frames)};
    if (!rule->layer) return frames;
    if (!layered.chunk) layered = frames;
  }
  return layered;
}

std::shared_ptr<const ComputedStyle> StyleQueries::computeAnimationFrame(
    Node node, ValueResolver& resolver, std::span<const MatchedBlock> blocks,
    const std::shared_ptr<const ComputedStyle>& base, StyleInputs inputs) const {
  QueryReads reads;
  const QueryContext query{node, false, reads};
  configure(query, inputs);
  inputs.functions.parentVariable = [this, node](std::string_view name) { return customValue(node, name); };
  const auto& element = *document_.element(node);
  StyleHints hints{.tag = document_.atoms().text(element.tag), .svg = !element.html};
  return resolver.computeTransient(blocks, document_.atoms(), hints, base, inputs);
}

std::shared_ptr<const ComputedStyle> StyleQueries::computeWithVariables(
    Node node, ValueResolver& resolver, std::span<const AuthoredValue> variables, StyleInputs inputs) const {
  const auto& element = *document_.element(node);
  if (node.slot >= restyleSlots_.size() || !restyleSlots_[node.slot].plan) return {};
  QueryReads reads;
  const QueryContext query{node, false, reads};
  configure(query, inputs);
  std::vector<MatchedBlock> blocks;
  for (const auto& block : restyleSlots_[node.slot].plan->candidates) {
    if (block.starting) continue;
    if (block.media || block.container) {
      const auto first = chunks_.at(block.chunk->identity).first;
      if (!queries_.matchesMedia(block.media ? first + block.media - 1 : 0)) continue;
      if (block.container && !queries_.matchesContainer(first + block.container - 1, key(node), reads)) continue;
    }
    blocks.push_back(block);
  }
  InlineStyle inlineStyle;
  if (element.inlineStyle) {
    inlineStyle.hasRollback = element.inlineStyle->hasRollback;
    inlineStyle.declarations = element.inlineStyle->declarations;
  }
  inlineStyle.declarations.insert(inlineStyle.declarations.end(), variables.begin(), variables.end());
  inlineStyle.hasCustom = true;
  // orders the blocks for this one computation instead of caching them
  inlineStyle.hasImportant = true;
  const auto* parent = document_.elementAt(element.parent);
  const StyleHints hints{.tag = document_.atoms().text(element.tag), .svg = !element.html};
  return resolver.computeMatched(blocks, document_.atoms(), hints, parent ? parent->computed : nullptr, inputs,
                                 nullptr, &inlineStyle);
}

std::shared_ptr<const ComputedStyle> StyleQueries::computePseudo(
    Node node, GeneratedPseudo pseudo, StyleHints hints, ValueResolver& resolver, StyleInputs inputs) {
  MatchPlan plan;
  document_.matchCandidates(node, plan.candidates, pseudo);
  plan.hasContainers = std::ranges::any_of(plan.candidates, [](const auto& rule) { return rule.container != 0; });
  if (plan.candidates.empty()) return {};
  QueryReads reads;
  const QueryContext query{node, false, reads};
  configure(query, inputs);
  inputs.functions.parentVariable = [this, node](std::string_view name) { return customValue(node, name); };
  const auto blocks = activeBlocks(node, plan, reads);
  std::shared_ptr<const ComputedStyle> computed;
  if (!blocks.empty()) {
    computed = resolver.computeMatched(blocks, document_.atoms(), hints, document_.element(node)->computed, inputs);
    if (computed) reads.values = valueReads(*computed, true);
  }
  // an unmatched @container rule still needs to learn when it starts matching
  if (reads != QueryReads{}) {
    needsMeasurement_ |= queries_.addReads(key(node), reads);
    restyleSlots_[node.slot].dynamicReads = true;
  }
  return computed;
}

std::optional<Color> StyleQueries::placeholderColor(Node node, ValueResolver& resolver) {
  const auto elementKey = key(node);
  const bool dirty = document_.element(node)->dirty;
  const auto cached = placeholderColors_.find(elementKey);
  if (!dirty && cached != placeholderColors_.end()) return cached->second;
  const auto computed = computePseudo(node, GeneratedPseudo::Placeholder,
      StyleHints{.tag = "#placeholder", .generated = true, .placeholder = true, .placeholderMultiline = true},
      resolver, {});
  std::optional<Color> result;
  if (const auto* color = computed ? computed->entry(StyleGroup::Inherited, PEACH_FIELD_color) : nullptr)
    result = Color{color->value[0], color->value[1], color->value[2], color->value[3]};
  if (!dirty && !needsMeasurement_) placeholderColors_.insert_or_assign(elementKey, result);
  return result;
}

void StyleQueries::dropPlaceholderColors() {
  placeholderColors_.clear();
  ++placeholderRevision_;
}

void StyleQueries::watchPlaceholder(uint32_t slot) {
  watchedPlaceholders_.insert(slot);
  restyledPlaceholders_.insert(slot);
}

std::optional<std::vector<int>> StyleQueries::takeRestyledPlaceholders() {
  std::vector<int> slots(restyledPlaceholders_.begin(), restyledPlaceholders_.end());
  restyledPlaceholders_.clear();
  if (std::exchange(takenPlaceholders_, placeholderRevision_) != placeholderRevision_) return {};
  return slots;
}

std::shared_ptr<const ComputedStyle> StyleQueries::resolveVirtualChildStyle(
    Node parent, std::string_view tag, std::string_view classes, ValueResolver& resolver) {
  const auto* owner = document_.element(parent);
  if (!owner || !owner->computed) return {};
  MatchPlan plan;
  document_.matchVirtualChild(parent, tag, classes, plan.candidates);
  plan.hasContainers = std::ranges::any_of(plan.candidates, [](const auto& rule) { return rule.container != 0; });
  QueryReads reads;
  StyleInputs inputs;
  const QueryContext query{parent, false, reads};
  configure(query, inputs);
  inputs.functions.parentVariable = [this, parent](std::string_view name) { return customValue(parent, name); };
  const auto blocks = activeBlocks(parent, plan, reads);
  return resolver.computeMatched(blocks, document_.atoms(), StyleHints{.tag = tag}, owner->computed, inputs);
}

std::shared_ptr<const QueryValueReads> StyleQueries::valueReads(const ComputedStyle& current, bool pseudo) {
  QueryValueReads reads;
  auto& atoms = document_.atoms();
  reads.inputs = current.dependencies.queryInputs;
  const auto dependencies = current.dependencies.bits;
  if (dependencies & ViewportWidth) reads.inputs |= QueryInput::width;
  if (dependencies & ViewportHeight) reads.inputs |= QueryInput::height;
  if (dependencies & RootFont) reads.inputs |= QueryInput::rootFont;
  if (dependencies & ColorScheme) reads.inputs |= QueryInput::scheme;
  if (dependencies & PlatformPalette) reads.inputs |= QueryInput::platformPalette;
  if (dependencies & EnvironmentValue) reads.inputs |= QueryInput::environment;
  if (dependencies & PlatformText) reads.inputs |= QueryInput::platformText;

  size_t hash = reads.inputs;
  reads.custom.reserve(current.dependencies.variables.size() + current.dependencies.parentVariables.size());
  const auto add = [&](std::string_view name, bool parent) {
    const auto atom = atoms.intern(name);
    const auto inherits = registrations_.inherits(atom);
    hashPart(hash, (uint64_t(atom) << 2) | (parent ? 2 : 0) | inherits);
    reads.custom.push_back({atom, parent, inherits});
  };
  for (const auto& name : current.dependencies.variables) add(name, false);
  for (const auto& read : current.dependencies.parentVariables) add(read.first, !pseudo);
  reads.declarations.reserve(current.variableOverrides.size());
  for (const auto& name : current.variableOverrides) {
    const auto atom = atoms.intern(name);
    reads.declarations.push_back(atom);
    hashPart(hash, atom);
  }
  if (reads.empty()) return {};
  auto [first, last] = valueReads_.equal_range(hash);
  for (auto it = first; it != last;) {
    if (auto shared = it->second.lock()) {
      if (*shared == reads) return shared;
      ++it;
    } else it = valueReads_.erase(it);
  }
  auto shared = std::make_shared<const QueryValueReads>(std::move(reads));
  if (valueReads_.size() >= 4096 && (valueReads_.size() & 4095) == 0)
    std::erase_if(valueReads_, [](const auto& entry) { return entry.second.expired(); });
  valueReads_.emplace(hash, shared);
  return shared;
}

StyleQueries::Publication StyleQueries::preparePublication(const ComputedStyle* previous,
                                                           const ComputedStyle& current) {
  auto& atoms = document_.atoms();
  Publication publication;
  if (previous != &current) {
    if (previous) for (const auto& name : previous->variableOverrides)
      if (!defines(&current, name)) publication.changed.push_back(atoms.intern(name));
    for (const auto& name : current.variableOverrides) {
      const auto atom = atoms.intern(name);
      const bool inherits = registrations_.inherits(atom);
      if (!defines(previous, name) || !sameValue(overrideValue(*previous, name, inherits),
                                                 overrideValue(current, name, inherits)))
        publication.changed.push_back(atom);
    }
  }
  publication.containerNames.reserve(current.containerNames.size());
  for (const auto& name : current.containerNames) publication.containerNames.push_back(atoms.intern(name));
  publication.axes = current.containerType == "size" ? QueryInline | QueryBlock :
    current.containerType == "inline-size" ? QueryInline : 0;
  publication.font = current.text().fontSize;
  publication.containerChanged = publication.axes || !publication.containerNames.empty() ||
    (previous && (previous->containerType != "normal" || !previous->containerNames.empty()));
  return publication;
}

void StyleQueries::publish(Node node, RestyleSlot& state, const Publication& publication, bool vertical, QueryReads reads) {
  const auto element = key(node);
  if (!publication.changed.empty()) {
    ++variableRevision_;
    queries_.customPropertiesChanged(element, publication.changed);
  }
  if (publication.containerChanged)
    queries_.setContainer(element, publication.containerNames, publication.axes, publication.font, vertical);
  const bool dynamic = reads.inputs || !reads.containers.empty();
  if (!dynamic && !state.dynamicReads && state.registeredValues == publication.values.get()) return;
  state.dynamicReads = dynamic;
  state.registeredValues = publication.values.get();
  reads.values = publication.values;
  queries_.setReads(element, std::move(reads));
}

void StyleQueries::retire(Node node) {
  if (!placeholderColors_.empty()) placeholderColors_.erase(key(node));
  if (watchedPlaceholders_.erase(node.slot)) restyledPlaceholders_.erase(node.slot);
  if (const auto* element = document_.element(node);
      element && element->computed && !element->computed->variableOverrides.empty())
    ++variableRevision_;
  queries_.retire(key(node));
  if (node.slot >= restyleSlots_.size()) return;
  auto& state = restyleSlots_[node.slot];
  if (state.node != node) return;
  indexInheritance(state, 0);
  detachPlan(state);
  state = {};
}

void StyleQueries::setEnvironment(QueryEnvironment environment) {
  environment.rootFont = queries_.environment().rootFont;
  environment.rootLineHeight = queries_.environment().rootLineHeight;
  environment.rootFontUsesPlatform = queries_.environment().rootFontUsesPlatform;
  if (changedQueryInputs(queries_.environment(), environment)) {
    ++environmentRevision_;
    ++animationRevision_;
    initialStyles_.clear();
    dropPlaceholderColors();
  }
  queries_.setEnvironment(std::move(environment));
}

void StyleQueries::setRootFont(double font, double lineHeight, bool usesPlatform) {
  auto environment = queries_.environment();
  if (environment.rootFont == font && environment.rootLineHeight == lineHeight &&
      environment.rootFontUsesPlatform == usesPlatform) return;
  ++animationRevision_;
  initialStyles_.clear();
  dropPlaceholderColors();
  environment.rootFont = font;
  environment.rootLineHeight = lineHeight;
  environment.rootFontUsesPlatform = usesPlatform;
  queries_.setEnvironment(std::move(environment));
}

bool StyleQueries::contentBox(Node node, std::optional<QuerySize> size) {
  const QueryContentBox box{key(node), size};
  return queries_.setContentBoxes(std::span(&box, 1));
}

void StyleQueries::invalidateReaders() {
  const auto changes = queries_.takeChanges();
  if (!changes.media.empty()) ++mediaRevision_;
  for (const auto element : changes.elements) document_.invalidate(asNode(element), false);
  for (auto media : changes.media) {
    const auto found = mediaPlans_.find(media);
    if (found == mediaPlans_.end()) continue;
    for (const auto* plan : found->second)
      for (const auto node : plan->elements) document_.invalidate(node, false);
  }
}

void StyleQueries::detachPlan(RestyleSlot& state) {
  if (!state.plan) return;
  auto& plan = *state.plan;
  if (const auto moved = plan.elements.back(); moved != state.node) {
    plan.elements[state.member] = moved;
    restyleSlots_[moved.slot].member = state.member;
  }
  plan.elements.pop_back();
  if (!plan.elements.empty()) return;
  for (auto media : plan.media) {
    auto found = mediaPlans_.find(media);
    found->second.erase(&plan);
    if (found->second.empty()) mediaPlans_.erase(found);
  }
}

void StyleQueries::attachPlan(Element& element, RestyleSlot& state, MatchAncestors& ancestors) {
  auto plan = planFor(element, ancestors);
  if (plan == state.plan && state.node == element.node) return;
  detachPlan(state);
  if (state.node != element.node) {
    indexInheritance(state, 0);
    state.registeredValues = nullptr;
    state.dynamicReads = false;
  }
  if (plan->elements.empty())
    for (auto media : plan->media) mediaPlans_[media].insert(plan.get());
  state.plan = std::move(plan);
  state.node = element.node;
  state.member = state.plan->elements.size();
  state.plan->elements.push_back(element.node);
}

void StyleQueries::indexInheritance(RestyleSlot& state, QueryElement parent) {
  if (state.inheritanceParent == parent) return;
  const auto child = key(state.node);
  if (state.inheritanceParent) {
    const auto indexed = inheritanceReaders_.find(state.inheritanceParent);
    indexed->second.erase(child);
    if (indexed->second.empty()) inheritanceReaders_.erase(indexed);
  }
  state.inheritanceParent = parent;
  if (parent) inheritanceReaders_[parent].insert(child);
}

void StyleQueries::invalidateInherited(const Element& element, const ComputedStyle* previous,
                                       bool displayChanged) {
  if (!displayChanged && (!previous || previous == element.computed.get())) return;
  for (const auto node : document_.generatedChildren(element.node))
    if (node) document_.invalidate(node, false);
  const auto invalidate = [&](Node child) {
    if (child.slot >= restyleSlots_.size() || restyleSlots_[child.slot].queuedPass != scopePass_)
      document_.invalidate(child, false);
  };
  // svg paint inherits outside the inherited group, so its children follow it the same way.
  if (displayChanged || previous->inheritedGroupPtr() != element.computed->inheritedGroupPtr() ||
      !sameSvgPaint(previous->svgPaint.get(), element.computed->svgPaint.get())) {
    for (auto slot = element.first; slot != noSlot;) {
      const auto* child = document_.elementAt(slot);
      invalidate(child->node);
      slot = child->next;
    }
  } else if (const auto indexed = inheritanceReaders_.find(key(element.node));
             indexed != inheritanceReaders_.end()) {
    for (const auto reader : indexed->second) {
      const auto* child = document_.element(asNode(reader));
      if (child && child->parent == element.node.slot) invalidate(child->node);
    }
  }
}

std::shared_ptr<StyleQueries::MatchPlan> StyleQueries::planFor(Element& element, MatchAncestors& ancestors) {
  const uint64_t sheetRevision = document_.sheetRevision();
  if (simplePlansRevision_ != sheetRevision) {
    simplePlans_.clear();
    retainedSimplePlans_ = 0;
    simplePlansRevision_ = sheetRevision;
  }
  const bool rnTag = document_.isRnTag(element.tag);
  const bool simpleEligible = !rnTag && !element.id && element.generated == GeneratedPseudo::None &&
      element.parent != noSlot;
  size_t simpleHash = 0;
  const auto attributeId = [](const Attribute& attr) { return std::pair{attr.name, attr.value->id}; };
  const auto sameKey = [&](const SimplePlan& entry, const Element& target) {
    return entry.tag == target.tag && entry.state == target.state && entry.html == target.html &&
        !entry.classList.owner_before(target.classList) && !target.classList.owner_before(entry.classList) &&
        std::ranges::equal(entry.attributes, target.attributes, {}, {}, attributeId);
  };
  if (simpleEligible) {
    simpleHash = element.tag;
    hashPart(simpleHash, (uint64_t(element.state) << 1) | uint64_t(element.html));
    for (const Atom name : element.classes()) hashPart(simpleHash, name);
    for (const auto& attr : element.attributes) {
      hashPart(simpleHash, attr.name);
      hashPart(simpleHash, size_t(attr.value->id));
    }
    auto [first, last] = simplePlans_.equal_range(simpleHash);
    for (auto it = first; it != last;) {
      if (auto plan = it->second.plan.lock()) {
        auto& entry = it->second;
        if (sameKey(entry, element)) {
          bool ancestorsOk = entry.absentAncestors.empty();
          if (!ancestorsOk) {
            const auto& filter = document_.ancestorFilter(element.parent, ancestors);
            ancestorsOk = std::ranges::none_of(entry.absentAncestors, [&](Feature f) {
              return filter.contains(f);
            });
          }
          if (ancestorsOk && !entry.absentParents.empty()) {
            const auto* parent = document_.elementAt(element.parent);
            ancestorsOk = !parent || std::ranges::none_of(entry.absentParents, [&](Feature f) {
              return f.op == SelectorOp::Id
                ? parent->id == f.atom
                : std::ranges::binary_search(parent->classes(), f.atom);
            });
          }
          if (ancestorsOk) {
            entry.lastUser = element.node;
            element.rematch = false;
            return plan;
          }
        }
        ++it;
      } else it = simplePlans_.erase(it);
    }
  }
  bool cacheable = false;
  if (rnTag) {
    candidates_.clear();
  } else if (simpleEligible) {
    document_.matchCandidates(element.node, candidates_, GeneratedPseudo::None, &ancestors,
                              &cacheable, &absentAncestors_, &absentParents_);
  } else {
    document_.matchCandidates(element.node, candidates_, GeneratedPseudo::None, &ancestors);
  }
  element.rematch = false;
  size_t hash = 0;
  for (const auto& block : candidates_) {
    hashPart(hash, block.chunk->identity);
    hashPart(hash, block.index);
    hashPart(hash, block.media);
    hashPart(hash, block.container);
    hashPart(hash, block.position.layer);
    hashPart(hash, uint32_t(block.starting) | (uint32_t(block.position.important) << 1) |
                  (uint32_t(block.position.origin) << 2));
  }
  std::shared_ptr<MatchPlan> plan;
  auto [first, last] = matchPlans_.equal_range(hash);
  for (auto it = first; it != last;) {
    if (auto existing = it->second.lock()) {
      if (existing->candidates == candidates_) {
        plan = std::move(existing);
        break;
      }
      ++it;
    } else it = matchPlans_.erase(it);
  }
  if (!plan) {
    plan = std::make_shared<MatchPlan>();
    plan->candidates = candidates_;
    plan->hasContainers = std::ranges::any_of(candidates_, [](const auto& block) { return block.container != 0; });
    for (const auto& block : candidates_) {
      if (block.media) plan->media.push_back(chunks_.at(block.chunk->identity).first + block.media - 1);
      plan->hasStarting |= block.starting;
    }
    std::ranges::sort(plan->media);
    plan->media.erase(std::unique(plan->media.begin(), plan->media.end()), plan->media.end());
    if (matchPlans_.size() >= 4096 && (matchPlans_.size() & 4095) == 0)
      std::erase_if(matchPlans_, [](const auto& entry) { return entry.second.expired(); });
    matchPlans_.emplace(hash, plan);
  }
  if (cacheable) {
    bool exists = false;
    for (auto [it, end] = simplePlans_.equal_range(simpleHash); it != end; ++it) {
      const auto& entry = it->second;
      if (!entry.plan.expired() && sameKey(entry, element) && entry.absentAncestors == absentAncestors_ &&
          entry.absentParents == absentParents_) {
        exists = true;
        break;
      }
    }
    if (!exists) {
      // perf: many attribute keys share one plan. retire stale keys on remount
      // even when another element still uses that plan.
      if (simplePlans_.size() >= std::max<size_t>(512, retainedSimplePlans_ * 2)) {
        std::erase_if(simplePlans_, [&](const auto& item) {
          const auto& entry = item.second;
          const auto* user = document_.element(entry.lastUser);
          return !user || entry.plan.expired() || !sameKey(entry, *user);
        });
        retainedSimplePlans_ = simplePlans_.size();
      }
      std::vector<std::pair<Atom, uint64_t>> attributes(element.attributes.size());
      std::ranges::transform(element.attributes, attributes.begin(), attributeId);
      simplePlans_.emplace(simpleHash, SimplePlan{
        element.tag, element.state, element.html,
        element.classList, std::move(attributes), absentAncestors_, absentParents_, plan, element.node,
      });
    }
  }
  return plan;
}

std::span<const MatchedBlock> StyleQueries::activeBlocks(Node node, MatchPlan& plan, QueryReads& reads) {
  if (!plan.hasContainers && plan.mediaRevision == mediaRevision_) return plan.active;
  auto& blocks = plan.hasContainers ? active_ : plan.active;
  blocks.clear();
  for (const auto& block : plan.candidates) {
    if (block.media || block.container) {
      const auto first = chunks_.at(block.chunk->identity).first;
      if (!queries_.matchesMedia(block.media ? first + block.media - 1 : 0)) continue;
      if (block.container && !queries_.matchesContainer(first + block.container - 1, key(node), reads))
        continue;
    }
    blocks.push_back(block);
  }
  plan.mediaRevision = mediaRevision_;
  return blocks;
}

Slot StyleQueries::variableScope(Slot slot) {
  const auto* element = document_.elementAt(slot);
  if (!element) return noSlot;
  if (slot >= restyleSlots_.size()) return variableScope(element->parent);
  auto& state = restyleSlots_[slot];
  if (state.scopePass == scopePass_) return state.variableScope;
  state.scopePass = scopePass_;
  const auto* style = element->computed.get();
  const auto inherits = [this](std::string_view name) {
    const auto* definition = registration(name);
    return !definition || definition->inherits;
  };
  state.variableScope = style && std::ranges::any_of(style->variableOverrides, inherits)
    ? slot : variableScope(element->parent);
  return state.variableScope;
}

size_t StyleQueries::restyle(ValueResolver& resolver, const StyleRestyleContext& context) {
  struct GroupKey {
    const ComputedStyle* previous;
    const ComputedGroup* inherited;
    const Variables* variables;
    const MatchPlan* plan;
    const InlineStyle* inlineStyle;

    bool operator==(const GroupKey&) const = default;
  };
  struct GroupHash {
    size_t operator()(const GroupKey& key) const {
      size_t hash = reinterpret_cast<uintptr_t>(key.plan);
      hashPart(hash, reinterpret_cast<uintptr_t>(key.previous));
      hashPart(hash, reinterpret_cast<uintptr_t>(key.inherited));
      hashPart(hash, reinterpret_cast<uintptr_t>(key.variables));
      hashPart(hash, reinterpret_cast<uintptr_t>(key.inlineStyle));
      return hash;
    }
  };
  std::unordered_multimap<GroupKey, Update, GroupHash> updated;
  struct ReadCache {
    std::shared_ptr<const ComputedStyle> style;
    std::shared_ptr<const QueryValueReads> reads;
  };
  std::unordered_map<const ComputedStyle*, ReadCache> readCache;
  Records changes;
  QueryReads reads;
  QueryContext query{{}, context.viewportVertical, reads};
  StyleInputs inputs = context.inputs ? *context.inputs : StyleInputs{};
  if (context.attribute) {
    inputs.functions.attribute = [&context, &query](ValueView name) {
      return context.attribute(context.data, query.node, name);
    };
    inputs.functions.attributeText = [this, &query](std::string_view name) -> std::optional<std::string_view> {
      const auto* element = document_.element(query.node);
      if (element && element->generated != GeneratedPseudo::None) element = document_.elementAt(element->parent);
      if (!element) return std::nullopt;
      const auto& atoms = document_.atoms();
      for (const auto& attr : element->attributes)
        if (atoms.text(element->html ? attr.key : attr.name) == name)
          return attr.text();
      return std::nullopt;
    };
  }
  const auto setFastParentVariable = [&] {
    inputs.functions.parentVariable = [this, &query](std::string_view name) {
      const auto* element = document_.element(query.node);
      return element ? customValueInPass(element->parent, name) : customValue(QueryElement(0), name);
    };
  };
  configure(query, inputs);
  setFastParentVariable();
  if (initialFontMetricsRevision_ != inputs.fontMetricsRevision) {
    initialFontMetricsRevision_ = inputs.fontMetricsRevision;
    initialStyles_.clear();
    dropPlaceholderColors();
  }
  size_t count = 0;
  auto dirty = std::exchange(restyleDirty_, {});
  auto levels = std::exchange(restyleLevels_, {});
  std::vector<Node> earlier;
  const auto displayed = [](const ComputedStyle* style) {
    if (!style) return false;
    const auto* entry = style->entry(StyleGroup::Box, PEACH_FIELD_display);
    return !entry || entry->value[0] != PEACH_ENUM_display_none;
  };
  for (;;) {
    ++scopePass_;
    updated.clear();
    size_t depth = 0;
    size_t lastDepth = 0;
    const auto collect = [&] {
      invalidateReaders();
      document_.takeDirty(dirty, false);
      for (const auto node : dirty) {
        const auto* element = document_.element(node);
        if (element->depth < depth) {
          earlier.push_back(node);
          continue;
        }
        if (node.slot >= restyleSlots_.size()) restyleSlots_.resize(size_t(node.slot) + 1);
        auto& state = restyleSlots_[node.slot];
        if (state.queuedPass == scopePass_) continue;
        state.queuedPass = scopePass_;
        if (element->depth >= levels.size()) levels.resize(size_t(element->depth) + 1);
        levels[element->depth].push_back(node);
        lastDepth = std::max<size_t>(lastDepth, size_t(element->depth) + 1);
      }
    };
    collect();
    if (!lastDepth) {
      restyleDirty_ = std::move(dirty);
      restyleLevels_ = std::move(levels);
      return count;
    }
    ++restyles_;
    MatchAncestors ancestors;
    while (depth < lastDepth) {
      auto& nodes = levels[depth++];
      for (const Node node : nodes) {
        if (!placeholderColors_.empty()) placeholderColors_.erase(key(node));
        if (watchedPlaceholders_.contains(node.slot)) restyledPlaceholders_.insert(node.slot);
        auto* element = document_.element(node);
        const auto* parent = document_.elementAt(element->parent);
        auto& state = restyleSlots_[node.slot];
        const bool rematch = element->rematch || !state.plan;
        if (rematch) attachPlan(*element, state, ancestors);
        const auto parentStyle = parent ? parent->computed : nullptr;
        const bool ancestorHidden = parent && parent->node.slot < restyleSlots_.size() &&
            restyleSlots_[parent->node.slot].displayHidden;
        const bool ancestorWasHidden = state.ancestorHidden;
        const auto inlineStyle = element->inlineStyle;
        StyleHints hints;
        hints.tag = document_.atoms().text(element->tag);
        if (context.hints) context.hints(context.data, *element, hints);
        const bool share = (!rematch || !element->computed) &&
            (!inlineStyle || (!element->computed && inlineStyle->interned)) &&
            !state.plan->hasContainers && !state.plan->hasStarting && node != context.root;
        const bool initial = !element->computed && share;
        GroupKey group{};
        std::optional<Slot> scope;
        const Update* change = nullptr;
        if (share) {
          group = {element->computed.get(),
            parentStyle ? parentStyle->inheritedGroupPtr().get() : nullptr,
            parentStyle ? parentStyle->variables.get() : nullptr, state.plan.get(), inlineStyle.get()};
          const auto [first, last] = updated.equal_range(group);
          for (auto it = first; it != last; ++it) {
            const auto& entry = it->second;
            if (entry.hints != hints ||
                !entry.computed->canReuseWithParent(entry.parent.get(), parentStyle.get())) continue;
            if (entry.scope && !scope) scope = variableScope(element->parent);
            if (!entry.scope || entry.scope == scope) {
              change = &entry;
              break;
            }
          }
        }
        reads = {};
        query.node = node;
        Update one;
        std::unique_ptr<InitialStyle>* initialEntry = nullptr;
        if (!change) {
          if (initial) {
            constexpr size_t sets = 1024;
            constexpr size_t ways = 2;
            if (initialStyles_.empty()) initialStyles_.resize(sets * ways);
            const auto* inherited = parentStyle ? parentStyle->inheritedGroupPtr().get() : nullptr;
            const auto* variables = parentStyle ? parentStyle->variables.get() : nullptr;
            size_t hash = reinterpret_cast<uintptr_t>(state.plan.get());
            hashPart(hash, reinterpret_cast<uintptr_t>(inherited));
            hashPart(hash, reinterpret_cast<uintptr_t>(variables));
            hashPart(hash, element->tag);
            hashPart(hash, reinterpret_cast<uintptr_t>(element->inlineStyle.get()));
            uint64_t mixed = static_cast<uint64_t>(hash);
            mixed ^= mixed >> 33;
            mixed *= 0xff51afd7ed558ccdULL;
            mixed ^= mixed >> 33;
            const size_t base = static_cast<size_t>(mixed & (sets - 1)) * ways;
            std::unique_ptr<InitialStyle>* victim = &initialStyles_[base];
            for (size_t way = 0; way < ways; ++way) {
              auto& slot = initialStyles_[base + way];
              if (!slot) {
                victim = &slot;
                continue;
              }
              auto& candidate = *slot;
              if (*victim && candidate.lastUse < (*victim)->lastUse) victim = &slot;
              const auto& cached = candidate.update;
              const bool inlineMatches = !candidate.inlineStyle.owner_before(element->inlineStyle) &&
                  !element->inlineStyle.owner_before(candidate.inlineStyle);
              if (candidate.plan == state.plan && inlineMatches && candidate.hints.view == hints &&
                  cached.computed->canReuseWithParent(cached.parent.get(), parentStyle.get())) {
                bool varsMatch = cached.computed->dependencies.parentVariables.empty();
                if (!varsMatch && candidate.variableRevision == variableRevision_ && cached.scope) {
                  if (!scope) scope = variableScope(element->parent);
                  varsMatch = cached.scope == scope;
                }
                if (!varsMatch) {
                  const Slot parentSlot = element->parent;
                  varsMatch = std::ranges::all_of(cached.computed->dependencies.parentVariables, [&](const auto& read) {
                    return sameValue(read.second, customValueInPass(parentSlot, read.first));
                  });
                }
                if (varsMatch) {
                  candidate.lastUse = ++initialUse_;
                  change = &cached;
                  break;
                }
              }
            }
            if (!change) initialEntry = victim;
          }
        }
        if (!change) {
          const auto blocks = activeBlocks(node, *state.plan, reads);
          one.previous = element->computed;
          if (state.plan->hasStarting) {
            std::vector<MatchedBlock> normal;
            for (const auto& block : blocks)
              if (!block.starting) normal.push_back(block);
            one.computed = resolver.computeMatched(normal, document_.atoms(), hints, parentStyle, inputs,
                                                   one.previous.get(), element->inlineStyle.get());
            if (normal.size() != blocks.size() && one.computed->transitions && !ancestorHidden &&
                (ancestorWasHidden || !displayed(one.previous.get())) && displayed(one.computed.get()))
              one.starting = resolver.computeMatched(blocks, document_.atoms(), hints, parentStyle, inputs,
                                                     nullptr, element->inlineStyle.get());
          } else {
            one.computed = resolver.computeMatched(blocks, document_.atoms(), hints, parentStyle, inputs,
                                                   one.previous.get(), element->inlineStyle.get());
          }
          if (context.apply) {
            one.changes.swap(changes);
            one.changes.clear();
            appendStyleChanges(one.previous.get(), *one.computed, one.changes);
          }
          one.publication = preparePublication(one.previous.get(), *one.computed);
          const auto& dependencies = one.computed->dependencies;
          const auto bits = dependencies.bits | (one.starting ? one.starting->dependencies.bits : 0);
          if ((bits & (ViewportWidth | ViewportHeight | RootFont | ColorScheme | EnvironmentValue | PlatformText)) ||
              dependencies.queryInputs || !dependencies.variables.empty() ||
              !dependencies.parentVariables.empty() || !one.computed->variableOverrides.empty()) {
            auto [cached, inserted] = readCache.try_emplace(one.computed.get());
            if (inserted) cached->second = {one.computed, valueReads(*one.computed)};
            one.publication.values = cached->second.reads;
          }
          if (initialEntry && !reads.inputs && reads.containers.empty() &&
              !(bits & (AttributeValue | ContainerWidth | ContainerHeight))) {
            one.parent = parentStyle;
            if (!dependencies.parentVariables.empty())
              one.scope = scope ? *scope : variableScope(element->parent);
            initialEntry->reset(new InitialStyle{state.plan, element->inlineStyle, OwnedHints(hints),
                                                 variableRevision_, ++initialUse_, std::move(one)});
            change = &(*initialEntry)->update;
          } else if (share && reads.containers.empty() && !(bits & (AttributeValue | ContainerWidth | ContainerHeight))) {
            one.parent = parentStyle;
            one.inlineStyle = inlineStyle;
            one.hints = hints;
            if (!dependencies.parentVariables.empty())
              one.scope = scope ? *scope : variableScope(element->parent);
            change = &updated.emplace(group, std::move(one))->second;
          } else change = &one;
        }
        element->computed = change->computed;
        const bool hidden = ancestorHidden || !displayed(change->computed.get());
        const bool displayChanged = state.displayHidden != hidden;
        state.displayHidden = hidden;
        state.ancestorHidden = ancestorHidden;
        indexInheritance(state, change->computed->explicitInheritance && parent &&
            element->generated == GeneratedPseudo::None ? key(parent->node) : 0);
        invalidateInherited(*element, change->previous.get(), displayChanged);
        const bool vertical = context.containerVertical &&
          context.containerVertical(context.data, node, *change->computed);
        publish(node, state, change->publication, vertical, std::move(reads));
        if (context.apply && (change->previous != change->computed || change->starting ||
                              ancestorWasHidden != ancestorHidden))
          context.apply(context.data, node, change->previous.get(), *change->computed, change->changes,
                        change->starting.get(), ancestorHidden, ancestorWasHidden);
        if (node == context.root &&
            (queries_.environment().rootFont != change->computed->rootFontSize ||
             queries_.environment().rootLineHeight != change->computed->rootLineHeight ||
             queries_.environment().rootFontUsesPlatform != change->computed->rootFontUsesPlatform)) {
          setRootFont(change->computed->rootFontSize, change->computed->rootLineHeight,
                      change->computed->rootFontUsesPlatform);
          configure(query, inputs);
          setFastParentVariable();
          updated.clear();
        }
        if (change == &one) changes.swap(one.changes);
        ++count;
      }
      nodes.clear();
      collect();
    }
    for (Node node : earlier) document_.invalidate(node, false);
    earlier.clear();
  }
}

const VariableRegistration* StyleQueries::registration(std::string_view name) const {
  const auto it = registrationValues_.find(name);
  return it == registrationValues_.end() ? nullptr : &it->second;
}

QueryElement StyleQueries::parent(QueryElement element) const {
  const auto* own = document_.element(asNode(element));
  if (!own) return 0;
  const auto* parent = document_.elementAt(own->parent);
  return parent ? key(parent->node) : 0;
}

bool StyleQueries::hasOverride(QueryElement element, std::string_view name) const {
  const auto* own = document_.element(asNode(element));
  return own && defines(own->computed.get(), name);
}

SharedValue StyleQueries::customValue(Node node, std::string_view name) const { return customValue(key(node), name); }

std::optional<Color> StyleQueries::resolveChildColor(Node node, ValueView value) const {
  const auto* parent = document_.element(node)->computed.get();
  if (!parent) return {};
  const auto& environment = queries_.environment();
  const FindVariableRegistration find = [this](std::string_view name) { return registration(name); };
  const LookupVariable lookup = [this, node, &find](std::string_view name) {
    const auto* property = find(name);
    return property && !property->inherits ? property->initial : customValue(node, name);
  };
  ValueDependencies reads;
  const auto tokens = substituteValue(value, lookup, {}, environment, find, reads);
  if (!tokens) return {};
  Color current{0, 0, 0, 1};
  if (const auto* color = parent->entry(StyleGroup::Inherited, PEACH_FIELD_color))
    std::copy_n(color->value, current.size(), current.begin());
  return resolveColor(*tokens, current, parent->text().nativeDark.value_or(false), reads.bits);
}

SharedValue StyleQueries::customValueInPass(Slot startSlot, std::string_view name) {
  const auto* property = registration(name);
  const bool inherits = !property || property->inherits;
  if (!inherits) {
    const auto* own = document_.elementAt(startSlot);
    if (own && defines(own->computed.get(), name)) return overrideValue(*own->computed, name, false);
    return property ? property->initial : nullptr;
  }
  for (Slot slot = variableScope(startSlot); slot != noSlot;) {
    const auto* own = document_.elementAt(slot);
    if (!own) break;
    if (defines(own->computed.get(), name)) return overrideValue(*own->computed, name, true);
    slot = variableScope(own->parent);
  }
  return property ? property->initial : nullptr;
}

SharedValue StyleQueries::customValue(QueryElement element, std::string_view name) const {
  const auto* property = registration(name);
  const bool inherits = !property || property->inherits;
  const auto* own = element ? document_.element(asNode(element)) : nullptr;
  while (own) {
    if (defines(own->computed.get(), name)) return overrideValue(*own->computed, name, inherits);
    if (!inherits) break;
    own = document_.elementAt(own->parent);
  }
  return property ? property->initial : nullptr;
}

}
