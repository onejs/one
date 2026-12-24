#include "document.h"
#include "computed_style.h"

#include <algorithm>
#include <bit>
#include <cstdlib>
#include <iterator>
#include <type_traits>
#include <utility>

namespace peach::css {
namespace {

bool space(char c) {
  return c == ' ' || c == '\t' || c == '\r' || c == '\n' || c == '\f';
}

template<class F> void eachBit(uint32_t bits, F visit) {
  while (bits) {
    const uint32_t bit = bits & (0u - bits);
    visit(bit);
    bits ^= bit;
  }
}

template<class Visit> void visitSubtree(const std::vector<Element>& elements, Slot root, Visit visit) {
  visit(root);
  Slot at = elements[root].last;
  if (at == noSlot) return;
  for (;;) {
    visit(at);
    if (elements[at].last != noSlot) {
      at = elements[at].last;
      continue;
    }
    while (at != root && elements[at].previous == noSlot) at = elements[at].parent;
    if (at == root) return;
    at = elements[at].previous;
  }
}

}

std::span<const Atom> Element::classes() const {
  if (!largeClasses.empty()) return largeClasses;
  const auto end = std::find(inlineClasses.begin(), inlineClasses.end(), 0);
  return {inlineClasses.begin(), end};
}

Atom Element::attribute(Atom name) const {
  const auto attr = std::ranges::lower_bound(attributes, name, {}, &Attribute::name);
  return attr == attributes.end() || attr->name != name ? 0 : attr->value;
}

const Element* StyleDocument::elementAt(Slot slot) const {
  return slot < elements_.size() && elements_[slot].node ? &elements_[slot] : nullptr;
}

const Element* StyleDocument::element(Node node) const {
  const auto* record = elementAt(node.slot);
  return record && record->node == node ? record : nullptr;
}

Element* StyleDocument::element(Node node) {
  return const_cast<Element*>(std::as_const(*this).element(node));
}

void StyleDocument::adopt(Node node, std::string_view tag, bool html) {
  if (!node || element(node)) return;
  if (const auto* occupant = elementAt(node.slot)) retire(occupant->node);
  if (node.slot >= elements_.size()) elements_.resize(size_t(node.slot) + 1);
  auto& record = elements_[node.slot];
  record.node = node;
  record.html = html;
  const Atom tagAtom = atoms_.intern(tag);
  record.tagKey = atoms_.lower(tagAtom);
  record.tag = html ? record.tagKey : tagAtom;
  indexElement(elementsByFeature_, record, true);
  refreshState(record);
  mark(node.slot);
}

void StyleDocument::adoptGenerated(Node node, Node origin, GeneratedPseudo generated) {
  if (!element(origin)) return;
  if (node.slot >= elements_.size()) elements_.resize(size_t(node.slot) + 1);
  auto& record = elements_[node.slot];
  record.node = node;
  record.generated = generated;
  record.tag = atoms_.intern("span");
  record.parent = origin.slot;
  record.depth = elements_[origin.slot].depth + 1;
  generatedChildren_[origin.slot][size_t(generated) - 1] = node;
  mark(node.slot);
}

std::span<const Node> StyleDocument::generatedChildren(Node origin) const {
  if (generatedChildren_.empty()) return {};
  const auto found = generatedChildren_.find(origin.slot);
  return found == generatedChildren_.end() ? std::span<const Node>{} : std::span<const Node>{found->second};
}

std::string_view StyleDocument::placeholder(Node origin) const {
  const auto* record = element(origin);
  return record && (record->state & PlaceholderShown)
      ? atoms_.text(record->attribute(placeholderAttribute_)) : std::string_view{};
}

bool StyleDocument::isButton(const Element& element) const {
  return isInputButton(element) || (element.html && atoms_.text(element.tagKey) == "button");
}

bool StyleDocument::isInputButton(const Element& element) const {
  if (!element.html || element.generated != GeneratedPseudo::None || atoms_.text(element.tagKey) != "input") return false;
  const auto type = atoms_.text(element.attribute(typeAttribute_));
  return cssEqual(type, "button") || cssEqual(type, "submit") || cssEqual(type, "reset");
}

std::string_view StyleDocument::buttonLabel(const Element& element) const {
  if (!isInputButton(element)) return {};
  if (const auto value = element.attribute(valueAttribute_)) return atoms_.text(value);
  const auto type = atoms_.text(element.attribute(typeAttribute_));
  return cssEqual(type, "submit") ? "Submit" : cssEqual(type, "reset") ? "Reset" : std::string_view{};
}

std::vector<Node> StyleDocument::takeGeneratedDirty() {
  flushSheets();
  auto result = std::exchange(generatedDirty_, {});
  std::erase_if(result, [&](Node origin) {
    auto* record = element(origin);
    if (!record) return true;
    record->generatedDirty = false;
    return false;
  });
  return result;
}

void StyleDocument::retire(Node node) {
  auto* record = element(node);
  if (!record) return;
  if (record->generated != GeneratedPseudo::None) {
    const auto found = generatedChildren_.find(record->parent);
    if (found != generatedChildren_.end()) {
      auto& generated = found->second[size_t(record->generated) - 1];
      if (generated == node) generated = {};
      if (std::ranges::none_of(found->second, [](Node child) { return bool(child); }))
        generatedChildren_.erase(found);
    }
    *record = {};
    return;
  }
  if (hover_ == node) hover({});
  if (active_ == node) active({});
  if (focus_ == node) focus({}, false);
  if (const auto* parent = elementAt(record->parent)) {
    auto childrenNow = childNodes(*parent);
    std::erase(childrenNow, node);
    children(parent->node, childrenNow, parent->hasText);
  }
  children(node, {}, false);
  indexElement(elementsByFeature_, *record, false);
  if (!generatedChildren_.empty()) generatedChildren_.erase(node.slot);
  *record = {};
}

void StyleDocument::retireBatch(std::span<Node> nodes) {
  if (nodes.empty() || discardDetached(nodes)) return;
  if (nodes.size() > 1) {
    struct DepthNode { uint32_t depth; Node node; };
    static_assert(std::is_trivially_copyable_v<DepthNode>);
    std::vector<DepthNode> ordered;
    ordered.reserve(nodes.size());
    for (const Node node : nodes) {
      const auto* record = element(node);
      ordered.push_back({record ? record->depth : 0u, node});
    }
    std::qsort(ordered.data(), ordered.size(), sizeof(DepthNode), [](const void* a, const void* b) {
      const uint32_t l = static_cast<const DepthNode*>(a)->depth;
      const uint32_t r = static_cast<const DepthNode*>(b)->depth;
      return l < r ? -1 : (l > r ? 1 : 0);
    });
    for (const auto& item : ordered) retire(item.node);
    return;
  }
  for (const Node node : nodes) retire(node);
}

bool StyleDocument::discardDetached(std::span<const Node> nodes) {
  if (nodes.size() < 2) return false;
  std::vector<Slot> slots;
  slots.reserve(nodes.size());
  for (const Node node : nodes) {
    if (element(node)) slots.push_back(node.slot);
  }
  if (slots.size() < 2) return false;
  std::ranges::sort(slots);
  slots.erase(std::unique(slots.begin(), slots.end()), slots.end());
  if (slots.size() < 2) return false;
  const auto inBatch = [&](Slot slot) {
    return slot != noSlot && std::ranges::binary_search(slots, slot);
  };
  size_t childrenCount = 0, attached = 0;
  std::vector<Slot> survivingParents;
  for (const Slot slot : slots) {
    const auto& record = elements_[slot];
    if (record.generated != GeneratedPseudo::None) continue;
    childrenCount += record.childCount;
    if (record.parent == noSlot) continue;
    if (inBatch(record.parent)) {
      ++attached;
    } else if (elementAt(record.parent)) {
      survivingParents.push_back(record.parent);
    }
  }
  // every child of a retiring node must also retire in this batch.
  if (childrenCount != attached) return false;
  const auto retiringTarget = [&](Node node) {
    return node && element(node) && inBatch(node.slot);
  };
  if (retiringTarget(hover_)) hover({});
  if (retiringTarget(active_)) active({});
  if (retiringTarget(focus_)) focus({}, false);
  for (const Slot slot : slots) elements_[slot].retiring = true;
  if (!survivingParents.empty()) {
    std::ranges::sort(survivingParents);
    survivingParents.erase(std::unique(survivingParents.begin(), survivingParents.end()), survivingParents.end());
    for (const Slot parentSlot : survivingParents) {
      const auto* parent = elementAt(parentSlot);
      if (!parent) continue;
      std::vector<Node> remaining;
      remaining.reserve(parent->childCount);
      for (Slot child = parent->first; child != noSlot; child = elements_[child].next) {
        if (!inBatch(child)) remaining.push_back(elements_[child].node);
      }
      children(parent->node, remaining, parent->hasText);
    }
  }
  for (const Slot slot : slots) {
    auto& record = elements_[slot];
    if (record.generated != GeneratedPseudo::None) {
      if (record.parent != noSlot && !inBatch(record.parent)) {
        const auto found = generatedChildren_.find(record.parent);
        if (found != generatedChildren_.end()) {
          auto& generated = found->second[size_t(record.generated) - 1];
          if (generated == record.node) generated = {};
          if (std::ranges::none_of(found->second, [](Node child) { return bool(child); }))
            generatedChildren_.erase(found);
        }
      }
      record = {};
      continue;
    }
    indexElement(elementsByFeature_, record, false);
    if (!generatedChildren_.empty()) generatedChildren_.erase(slot);
    record = {};
  }
  return true;
}

std::vector<Node> StyleDocument::childNodes(const Element& parent) const {
  std::vector<Node> result;
  result.reserve(parent.childCount);
  for (Slot child = parent.first; child != noSlot; child = elements_[child].next)
    result.push_back(elements_[child].node);
  return result;
}

void StyleDocument::children(Node parent, std::span<const Node> childrenNow, bool hasText) {
  auto* record = element(parent);
  if (!record) return;
  if (record->childCount == childrenNow.size()) {
    Slot previous = record->first;
    const bool unchanged = std::ranges::all_of(childrenNow, [&](Node child) {
      if (previous == noSlot || elements_[previous].node != child) return false;
      previous = elements_[previous].next;
      return true;
    });
    if (unchanged && previous == noSlot) {
      if (record->hasText != hasText) {
        record->hasText = hasText;
        if (!record->childCount) changeFeature(parent.slot, {SelectorOp::Empty});
      }
      return;
    }
  }

  if (childScratchDepth_ == childScratch_.size()) childScratch_.emplace_back();
  auto& [seen, attached, edgeChanges] = childScratch_[childScratchDepth_++];
  struct RestoreDepth {
    size_t& depth;
    ~RestoreDepth() { --depth; }
  } restoreDepth{childScratchDepth_};
  seen.clear();
  seen.reserve(childrenNow.size());
  for (const Node child : childrenNow) {
    if (!element(child) || child == parent) return;
    seen.push_back(child.slot);
  }
  std::ranges::sort(seen);
  if (std::ranges::adjacent_find(seen) != seen.end()) return;
  const auto contains = [&](Slot slot) {
    if (seen.size() == 1) return seen.front() == slot;
    return !seen.empty() && slot >= seen.front() && slot <= seen.back() && std::ranges::binary_search(seen, slot);
  };
  for (Slot ancestor = seen.empty() ? noSlot : record->parent; ancestor != noSlot; ancestor = elements_[ancestor].parent)
    if (contains(ancestor)) return;
  for (const Node child : childrenNow) {
    if (const auto* oldParent = elementAt(elements_[child.slot].parent);
        oldParent && oldParent->node != parent) {
      auto siblings = childNodes(*oldParent);
      std::erase_if(siblings, [&](Node sibling) { return contains(sibling.slot); });
      children(oldParent->node, siblings, oldParent->hasText);
    }
  }

  flushSheets();
  const bool wasEmpty = !record->childCount && !record->hasText;
  const bool isEmpty = childrenNow.empty() && !hasText;
  const bool siblingSelectors = invalidations_.contains({SelectorOp::Previous});
  const bool positional = invalidations_.contains({SelectorOp::Nth});
  // the reparenting above only edits other parents' child lists.
  for (Slot old = record->first; old != noSlot;) {
    auto& child = elements_[old];
    const Slot slot = old;
    old = child.next;
    if (contains(slot)) continue;
    const auto edges = child.edges;
    child.parent = child.previous = child.next = noSlot;
    child.edges = 0;
    child.index = 0;
    child.depth = 0;
    // retirement unlinks and refreshes any surviving descendants before restyle.
    if (child.retiring) continue;
    if (edges) changeFeature(slot, {SelectorOp::Edges});
    markSubtree(slot);
    if (hasInheritedState_) refreshStateSubtree(slot);
  }

  record->first = childrenNow.empty() ? noSlot : childrenNow.front().slot;
  record->last = childrenNow.empty() ? noSlot : childrenNow.back().slot;
  record->childCount = static_cast<uint32_t>(childrenNow.size());
  record->hasText = hasText;
  attached.clear();
  edgeChanges.clear();
  for (size_t index = 0; index < childrenNow.size(); ++index) {
    const Slot slot = childrenNow[index].slot;
    auto& child = elements_[slot];
    if (child.parent != parent.slot) attached.push_back(slot);
    child.parent = parent.slot;
    child.depth = record->depth + 1;
    child.previous = index ? childrenNow[index - 1].slot : noSlot;
    child.next = index + 1 == childrenNow.size() ? noSlot : childrenNow[index + 1].slot;
    child.index = static_cast<uint32_t>(index + 1);
    const uint8_t edges = (child.previous == noSlot ? 1 : 0) | (child.next == noSlot ? 2 : 0);
    if (child.edges != edges) edgeChanges.push_back(slot);
    child.edges = edges;
  }

  for (const Slot slot : attached) {
    markSubtree(slot);
    if (hasInheritedState_) refreshStateSubtree(slot);
  }
  if (hasInheritedState_ && atoms_.text(record->tagKey) == "fieldset" && record->state & Disabled)
    refreshStateSubtree(parent.slot);
  for (const Slot slot : edgeChanges) changeFeature(slot, {SelectorOp::Edges});
  for (const Node child : childrenNow) {
    if (siblingSelectors) changeFeature(child.slot, {SelectorOp::Previous});
    if (positional) changeFeature(child.slot, {SelectorOp::Nth});
  }
  if (wasEmpty != isEmpty) changeFeature(parent.slot, {SelectorOp::Empty});
  changeFeature(parent.slot, {SelectorOp::Has});
  if (hover_) updateChain(hoverChain_, hover_, Hover);
  if (active_) updateChain(activeChain_, active_, Active);
  if (focus_) updateChain(focusChain_, focus_, FocusWithin);
}

void StyleDocument::identity(Node node, std::optional<std::string_view> id,
                             std::optional<std::string_view> className) {
  auto* record = element(node);
  if (!record) return;
  const AttributeChange selectors[] = {
    {"id", id.value_or(""), !id}, {"class", className.value_or(""), !className},
  };
  attributes(node, selectors);
  const Atom idAtom = id && !id->empty() ? atoms_.intern(*id) : 0;
  if (record->id != idAtom) {
    if (record->id) {
      const Feature feature{SelectorOp::Id, record->id};
      indexFeature(elementsByFeature_, node.slot, feature, false);
      changeFeature(node.slot, feature);
    }
    record->id = idAtom;
    if (idAtom) {
      const Feature feature{SelectorOp::Id, idAtom};
      indexFeature(elementsByFeature_, node.slot, feature, true);
      changeFeature(node.slot, feature);
    }
  }

  const Atom classAtom = className ? atoms_.intern(*className) : 0;
  auto& recipe = classRecipes_[classAtom % classRecipes_.size()];
  auto& names = recipe.names;
  if (recipe.text != classAtom) {
    recipe.text = classAtom;
    names.clear();
    std::string_view remaining = className.value_or("");
    while (!remaining.empty()) {
      while (!remaining.empty() && space(remaining.front())) remaining.remove_prefix(1);
      if (remaining.empty()) break;
      const auto end = std::find_if(remaining.begin(), remaining.end(), space);
      const size_t length = end - remaining.begin();
      names.push_back(atoms_.intern(remaining.substr(0, length)));
      remaining.remove_prefix(length);
    }
    std::ranges::sort(names);
    names.erase(std::unique(names.begin(), names.end()), names.end());
  }
  if (std::ranges::equal(record->classes(), names)) return;
  const auto inlineBefore = record->inlineClasses;
  const auto largeBefore = std::move(record->largeClasses);
  record->largeClasses.clear();
  const auto inlineEnd = std::find(inlineBefore.begin(), inlineBefore.end(), 0);
  const std::span<const Atom> before = largeBefore.empty()
      ? std::span<const Atom>(inlineBefore.begin(), inlineEnd) : std::span<const Atom>(largeBefore);
  record->inlineClasses.fill(0);
  if (names.size() <= record->inlineClasses.size())
    std::ranges::copy(names, record->inlineClasses.begin());
  else record->largeClasses = names;

  for (size_t older = 0, newer = 0; older < before.size() || newer < names.size();) {
    if (older < before.size() && newer < names.size() && before[older] == names[newer]) {
      ++older;
      ++newer;
      continue;
    }
    const bool added = older == before.size() || (newer < names.size() && names[newer] < before[older]);
    const Atom name = added ? names[newer++] : before[older++];
    const Feature feature{SelectorOp::Class, name};
    if (added) elementsByFeature_[feature].insert(node.slot);
    else indexFeature(elementsByFeature_, node.slot, feature, false);
    changeFeature(node.slot, feature);
  }
}

void StyleDocument::attributes(Node node, std::span<const AttributeChange> changes) {
  auto* record = element(node);
  if (!record) return;
  bool changed = false, stateChanged = false, inheritedStateChanged = false, presentationChanged = false;
  for (const auto& change : changes) {
    const Atom raw = atoms_.intern(change.name);
    const Atom key = atoms_.lower(raw);
    const Atom name = record->html ? key : raw;
    auto attr = std::ranges::lower_bound(record->attributes, name, {}, &Attribute::name);
    const bool exists = attr != record->attributes.end() && attr->name == name;
    const Feature feature{SelectorOp::Attribute, key};
    if (change.remove) {
      if (!exists) continue;
      record->attributes.erase(attr);
      if (std::ranges::none_of(record->attributes, [&](const auto& item) { return item.key == key; }))
        indexFeature(elementsByFeature_, node.slot, feature, false);
    } else {
      const Atom value = atoms_.intern(change.value);
      if (!exists) {
        record->attributes.insert(attr, {name, value, key});
        indexFeature(elementsByFeature_, node.slot, feature, true);
      } else {
        if (attr->value == value) continue;
        attr->value = value;
      }
    }
    changed = true;
    presentationChanged |= !record->html && isSvgPresentationAttribute(change.name);
    const auto attribute = atoms_.text(key);
    inheritedStateChanged |= attribute == "disabled" || attribute == "contenteditable";
    stateChanged |= attribute == "type" || attribute == "checked" || attribute == "selected" ||
      attribute == "open" || attribute == "required" || attribute == "href" || attribute == "readonly" ||
      attribute == "value" || attribute == "defaultvalue" || attribute == "placeholder";
    if (attribute == "placeholder" && (record->state & PlaceholderShown)) mark(node.slot);
    changeFeature(node.slot, feature);
  }
  if (presentationChanged) {
    std::vector<Attribute> presented;
    for (const auto& attribute : record->attributes)
      if (isSvgPresentationAttribute(atoms_.text(attribute.name))) presented.push_back(attribute);
    record->svgPresentation = presented.empty() ? 0 :
        svgPresentations_.try_emplace(std::move(presented), uint32_t(svgPresentations_.size() + 1)).first->second;
    mark(node.slot);
  }
  if (inheritedStateChanged) {
    hasInheritedState_ = true;
    refreshStateSubtree(node.slot);
  } else if (stateChanged) refreshState(*record);
  if (changed) {
    const auto invalidateReader = [&](const Element& reader) {
      if (reader.computed && (reader.computed->dependencies.bits & AttributeValue))
        mark(reader.node.slot, false);
    };
    invalidateReader(*record);
    for (const auto child : generatedChildren(node))
      if (const auto* reader = element(child)) invalidateReader(*reader);
  }
}

void StyleDocument::inlineStyle(Node node, std::span<const InlineDeclaration> input, uint32_t retained) {
  auto* record = element(node);
  if (!record || (!record->inlineStyle && input.empty())) return;
  if (!retained && !input.empty()) {
    if (auto cached = inlineStyles_.find(input)) {
      if (record->inlineStyle != cached) {
        record->inlineStyle = std::move(cached);
        mark(node.slot, false);
      }
      return;
    }
  }
  auto style = record->inlineStyle;
  if (!style) style = std::make_shared<InlineStyle>();
  else if (style->interned) {
    style = std::make_shared<InlineStyle>(*style);
    style->interned = false;
    style->input.clear();
  }
  const bool changed = updateInlineStyle(input, *style, inlineTokens_, retained);
  if (!changed) return;
  if (style->declarations.empty()) style.reset();
  else if (!retained) inlineStyles_.insert(input, style);
  record->inlineStyle = std::move(style);
  mark(node.slot, false);
}

void StyleDocument::state(Node node, uint32_t set, uint32_t clear) {
  auto* record = element(node);
  if (!record) return;
  constexpr uint32_t owned = Disabled | Enabled | Checked | Open | Required | Optional |
    ReadOnly | ReadWrite | Link | AnyLink | Indeterminate | PlaceholderShown | PopoverOpen | Modal;
  set &= owned;
  clear &= owned & ~set;
  record->stateSet = (record->stateSet | set) & ~clear;
  record->stateClear = (record->stateClear | clear) & ~set;
  refreshState(*record);
}

bool StyleDocument::textValueEmpty(Node node, std::optional<bool> empty) {
  auto* record = element(node);
  if (!record || record->textValueEmpty == empty) return false;
  record->textValueEmpty = empty;
  const auto previous = record->state;
  refreshState(*record);
  return previous != record->state;
}

void StyleDocument::setState(Element& element, uint32_t state) {
  const uint32_t changed = element.state ^ state;
  hasInheritedState_ |= (state & Disabled) != 0;
  element.state = state;
  if ((changed & PlaceholderShown) || ((changed & (Active | Disabled)) && isButton(element)))
    mark(element.node.slot);
  eachBit(changed, [&](uint32_t bit) {
    const Feature feature{SelectorOp::State, bit};
    indexFeature(elementsByFeature_, element.node.slot, feature, state & bit);
    changeFeature(element.node.slot, feature);
  });
}

void StyleDocument::refreshState(Element& element) {
  constexpr uint32_t pointer = Hover | Active | Focus | FocusVisible | FocusWithin;
  const auto tag = atoms_.text(element.tagKey);
  uint32_t derived = element.state & pointer;
  const auto has = [&](std::string_view attr) { return element.attribute(atoms_.intern(attr)) != 0; };
  const bool input = tag == "input", textarea = tag == "textarea", select = tag == "select";
  const bool control = input || textarea || select || tag == "button" || tag == "option" ||
    tag == "optgroup" || tag == "fieldset";
  bool disabled = control && has("disabled");
  if (control && !disabled) {
    const Element* branch = &element;
    for (auto* ancestor = elementAt(branch->parent); ancestor;
         branch = ancestor, ancestor = elementAt(ancestor->parent)) {
      const auto container = atoms_.text(ancestor->tagKey);
      if (!(ancestor->state & Disabled)) continue;
      if (container == "optgroup" && tag == "option") {
        disabled = true;
        break;
      }
      if (container != "fieldset" || !ancestor->attribute(atoms_.intern("disabled"))) continue;
      Slot legend = ancestor->first;
      while (legend != noSlot && atoms_.text(elements_[legend].tagKey) != "legend")
        legend = elements_[legend].next;
      if (branch->node.slot != legend) {
        disabled = true;
        break;
      }
    }
  }
  if (control) derived |= disabled ? Disabled : Enabled;
  if ((tag == "details" || tag == "dialog") && has("open")) derived |= Open;
  if ((tag == "a" || tag == "area") && has("href")) derived |= Link | AnyLink;

  const auto type = input ? atoms_.lower(element.attribute(typeAttribute_)) : 0;
  const auto typeName = atoms_.text(type);
  const bool requiredInput = input && typeName != "hidden" && typeName != "range" &&
    typeName != "color" && typeName != "button" && typeName != "reset" &&
    typeName != "submit" && typeName != "image";
  if (requiredInput || textarea || select) derived |= has("required") ? Required : Optional;
  if ((input && (typeName == "checkbox" || typeName == "radio") && has("checked")) ||
      (tag == "option" && has("selected"))) derived |= Checked;
  const bool textInput = input && (typeName.empty() || typeName == "text" || typeName == "search" ||
    typeName == "tel" || typeName == "url" || typeName == "email" || typeName == "password" ||
    typeName == "number");
  const auto declaredEditable = [&](const Element& entry) -> std::optional<bool> {
    const auto edit = atoms_.lower(entry.attribute(editableAttribute_));
    if (!edit) return std::nullopt;
    const auto value = atoms_.text(edit);
    if (value == "false") return false;
    if (value.empty() || value == "true" || value == "plaintext-only") return true;
    return std::nullopt;
  };
  auto editable = declaredEditable(element);
  for (auto* parent = elementAt(element.parent); !editable && parent; parent = elementAt(parent->parent)) {
    if (parent->generated == GeneratedPseudo::None) {
      editable = parent->contentEditable;
      break;
    }
    editable = declaredEditable(*parent);
  }
  element.contentEditable = editable.value_or(false);
  if (tag == "progress" && !has("value")) derived |= Indeterminate;
  if ((textarea || textInput) && has("placeholder")) {
    auto value = element.attribute(atoms_.intern("value"));
    if (!value) value = element.attribute(atoms_.intern("defaultvalue"));
    if (element.textValueEmpty.value_or(!value || atoms_.text(value).empty())) derived |= PlaceholderShown;
  }
  const bool writable = element.contentEditable || ((textInput || textarea) && !has("readonly") && !(derived & Disabled));
  derived |= writable ? ReadWrite : ReadOnly;
  const uint32_t overrideMask = element.textValueEmpty ? ~uint32_t(PlaceholderShown) : ~uint32_t(0);
  setState(element, (derived | (element.stateSet & overrideMask)) & ~(element.stateClear & overrideMask));
}

void StyleDocument::refreshStateSubtree(Slot slot) {
  visitSubtree(elements_, slot, [&](Slot at) {
    refreshState(elements_[at]);
  });
}

void StyleDocument::updateChain(std::vector<Node>& chain, Node target, uint32_t bit) {
  std::vector<Node> next;
  for (const auto* current = element(target); current; current = elementAt(current->parent))
    next.push_back(current->node);
  auto oldEnd = chain.size(), newEnd = next.size();
  while (oldEnd && newEnd && chain[oldEnd - 1] == next[newEnd - 1]) {
    --oldEnd;
    --newEnd;
  }
  for (size_t i = 0; i < oldEnd; ++i)
    if (auto* old = element(chain[i])) setState(*old, old->state & ~bit);
  for (size_t i = 0; i < newEnd; ++i)
    if (auto* current = element(next[i])) setState(*current, current->state | bit);
  chain = std::move(next);
}

void StyleDocument::hover(Node target) {
  if (hover_ == target) return;
  hover_ = target;
  updateChain(hoverChain_, target, Hover);
}

void StyleDocument::active(Node target) {
  if (active_ == target) return;
  active_ = target;
  updateChain(activeChain_, target, Active);
}

void StyleDocument::focus(Node target, bool visible) {
  if (focus_ != target) {
    if (auto* before = element(focus_)) setState(*before, before->state & ~(Focus | FocusVisible));
    focus_ = target;
    updateChain(focusChain_, target, FocusWithin);
  }
  if (auto* after = element(target))
    setState(*after, ((after->state & ~FocusVisible) | Focus) | (visible ? uint32_t(FocusVisible) : 0));
}

void StyleDocument::clearInteractionInSubtree(Slot root) {
  const auto inSubtree = [&](Node target) {
    if (!target || !element(target)) return false;
    for (const auto* at = element(target); at; at = elementAt(at->parent))
      if (at->node.slot == root) return true;
    return false;
  };
  if (inSubtree(hover_)) hover({});
  if (inSubtree(active_)) active({});
  if (inSubtree(focus_)) focus({}, false);
}

void StyleDocument::mark(Slot slot, bool rematch) {
  if (!elementAt(slot)) return;
  auto& element = elements_[slot];
  element.rematch |= rematch;
  const bool generatedContent = hasGeneratedRules(GeneratedPseudo::Before) ||
      hasGeneratedRules(GeneratedPseudo::After);
  const bool labelled = rematch && isInputButton(element);
  if (rematch && element.generated == GeneratedPseudo::None &&
      (generatedContent || labelled || (element.state & PlaceholderShown) || !generatedChildren_.empty())) {
    const auto generated = generatedChildren(element.node);
    if (!element.generatedDirty && (generatedContent || labelled || (element.state & PlaceholderShown) ||
        (!generated.empty() && (generated[0] || generated[1] || generated[size_t(GeneratedPseudo::Placeholder) - 1])))) {
      element.generatedDirty = true;
      generatedDirty_.push_back(element.node);
    }
    for (const auto child : generated) {
      if (!child) continue;
      elements_[child.slot].depth = element.depth + 1;
      mark(child.slot);
    }
  }
  if (element.dirty) return;
  element.dirty = true;
  dirty_.push_back(slot);
}

void StyleDocument::markSubtree(Slot slot) {
  visitSubtree(elements_, slot, [&](Slot at) {
    auto& element = elements_[at];
    if (at != slot) element.depth = elements_[element.parent].depth + 1;
    mark(at);
  });
}

void StyleDocument::invalidate(Node node, bool rematch) {
  if (element(node)) mark(node.slot, rematch);
}

void StyleDocument::fontMetricsChanged() {
  ++fontMetricsRevision_;
  for (const auto& element : elements_)
    if (element.node && element.computed && (element.computed->dependencies.bits & FontMetrics))
      mark(element.node.slot, false);
}

void StyleDocument::takeDirty(std::vector<Node>& result, bool parentFirst) {
  flushSheets();
  if (parentFirst && dirty_.size() > 1) {
    std::vector<uint64_t> keyed;
    keyed.reserve(dirty_.size());
    for (const Slot slot : dirty_) keyed.push_back((uint64_t(elements_[slot].depth) << 32) | slot);
    std::qsort(keyed.data(), keyed.size(), sizeof(uint64_t), [](const void* a, const void* b) {
      const uint64_t l = *static_cast<const uint64_t*>(a);
      const uint64_t r = *static_cast<const uint64_t*>(b);
      return l < r ? -1 : (l > r ? 1 : 0);
    });
    for (size_t i = 0; i < keyed.size(); ++i) dirty_[i] = static_cast<Slot>(keyed[i]);
  }
  result.clear();
  result.reserve(dirty_.size());
  for (const Slot slot : dirty_) {
    auto& element = elements_[slot];
    if (!element.node || !element.dirty) continue;
    element.dirty = false;
    result.push_back(element.node);
  }
  dirty_.clear();
}

}
