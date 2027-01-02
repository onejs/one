#include "css_host.h"

#ifndef PEACH_NO_CSS_CASCADE

#include "css_animation.h"
#include "css_filter_motion.h"
#include "css_media.h"
#include "css_transition.h"
#include "css_vector.h"
#include "css_viewport.h"
#include "../peach_core_closure.h"
#include "../peach_core_dom_route.h"
#include "../dom/geometry.h"
#include "../services/service_value.h"
#include "../../text/utf8.h"
#include "../../layout/block_layout.h"
#include "../../layout/layout.h"
#include "../../paint/walk_order.h"
#include "../input/touch_action.h"
#include "../vector/vector.h"
#include "../style/cascade/style_queries.h"
#include "../style/cascade/value_inline.h"
#include "../../scene_table.h"
#include "../style/peach_core_closure_fields.h"
#include "../style/transform_matrix.h"
#include "peach_core_user_agent_css.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <ranges>
#include <unordered_map>
#include <unordered_set>
#include <unicode/uchar.h>
#include <unicode/ubrk.h>
#include <unicode/utext.h>
#include <unicode/utf8.h>

#ifdef __EMSCRIPTEN__
#include <emscripten/emscripten.h>
#endif

using namespace peach::css;
using namespace peach_core_impl;

namespace {
constexpr uint32_t kTag = 1, kId = 2, kClass = 4, kAttributes = 8, kInline = 16, kVirtual = 32, kSvg = 64,
    kSvgPlacement = 128, kClassDefinition = 256, kClassReference = 512, kInlineSuffix = 1024,
    kListen = 2048, kState = 4096, kResidentClass = 8192;
constexpr uint32_t kTextReference = UINT32_MAX - 1;

class Input {
 public:
  explicit Input(std::span<const uint8_t> data, bool validated = false, CssElementBatch* batch = nullptr)
      : data_(data), validated_(validated), batch_(batch) {}

  uint32_t word() {
    if (data_.size() < 4) {
      valid = false;
      return 0;
    }
    const uint32_t value = data_[0] | (uint32_t(data_[1]) << 8) |
        (uint32_t(data_[2]) << 16) | (uint32_t(data_[3]) << 24);
    data_ = data_.subspan(4);
    return value;
  }

  std::optional<std::string_view> optionalText() {
    const size_t length = word();
    if (length == UINT32_MAX) return std::nullopt;
    if (length == kTextReference) {
      const uint32_t offset = word(), size = word();
      const auto source = batch_ ? batch_->bytes : std::span<const uint8_t>{};
      if (!valid || !size || offset > source.size() || size > source.size() - offset) {
        valid = false;
        return {};
      }
      const auto* start = reinterpret_cast<const char*>(source.data() + offset);
      const auto key = (uint64_t(offset) << 32) | size;
      if (!validated_ && !batch_->verifiedText.contains(key)) {
        valid = validUtf8(start, size);
        if (valid) batch_->verifiedText.insert(key);
      }
      return std::string_view{start, size};
    }
    if (length > data_.size()) {
      valid = false;
      return {};
    }
    const char* start = reinterpret_cast<const char*>(data_.data());
    valid &= validated_ || validUtf8(start, length);
    data_ = data_.subspan(length);
    return std::string_view{start, length};
  }

  std::string_view text() {
    const auto value = optionalText();
    valid &= value.has_value();
    return value.value_or(std::string_view{});
  }

  double number() {
    const uint64_t low = word();
    const double value = std::bit_cast<double>(low | (uint64_t(word()) << 32));
    valid &= std::isfinite(value);
    return value;
  }

  std::span<const uint8_t> remainder() const { return data_; }
  bool valid = true;

 private:
  std::span<const uint8_t> data_;
  bool validated_;
  CssElementBatch* batch_;
};

struct ElementInput {
  uint32_t flags;
  uint32_t classId = 0;
  std::string_view tag;
  std::optional<std::string_view> id, classes;
  std::vector<AttributeChange> attributes;
  std::vector<InlineDeclaration> declarations;
  uint32_t retainedDeclarations = 0;
  std::optional<uint32_t> svgReference;
  uint32_t svgParent = 0, svgOrder = 0;
  DomReactListen listen;
  DomHostFocus hostFocus = 0;
};

bool readElementIdentity(Input& input, ElementInput& result) {
  const uint32_t flags = result.flags = input.word();
  constexpr auto classFlags = kClassDefinition | kClassReference;
  if (!flags || (flags & ~(kTag | kId | kClass | kAttributes | kInline | kVirtual | kSvg | kSvgPlacement |
                           classFlags | kInlineSuffix | kListen | kState | kResidentClass)) || ((flags & kInlineSuffix) && !(flags & kInline))) return false;
  if (flags & kSvg) result.svgReference = input.word();
  if (flags & kSvgPlacement) {
    if (!result.svgReference) return false;
    result.svgParent = input.word();
    result.svgOrder = input.word();
    if (!result.svgParent) return false;
  }
  if (flags & kTag) result.tag = input.text();
  return input.valid;
}

template <bool Collect>
bool readElement(std::span<const uint8_t> bytes, ElementInput& result, CssElementBatch* batch) {
  result.classId = 0;
  result.tag = {};
  result.classes.reset();
  result.svgReference.reset();
  result.attributes.clear();
  result.declarations.clear();
  // payloads are validated before the transaction takes ownership.
  Input input(bytes, Collect, batch);
  constexpr auto classFlags = kClassDefinition | kClassReference;
  if (!readElementIdentity(input, result)) return false;
  const auto flags = result.flags;
  if (flags & kId) result.id = input.optionalText();
  if (flags & classFlags) {
    if (!(flags & kClass) || (flags & classFlags) == classFlags) return false;
    result.classId = input.word();
    if (!result.classId) return false;
  }
  if ((flags & kClass) && !(flags & kClassReference)) {
    result.classes = input.optionalText();
    if ((flags & kClassDefinition) && !result.classes) return false;
  }
  if (flags & kAttributes) {
    const auto count = input.word();
    if (count > input.remainder().size() / 8) return false;
    if constexpr (Collect) result.attributes.reserve(count);
    for (uint32_t at = 0; at < count; ++at) {
      const auto name = input.text(), value = input.text();
      if (name.empty() || name == "id" || name == "class" || !input.valid) return false;
      if constexpr (Collect) result.attributes.push_back({name, value});
    }
  }
  if (flags & kInline) {
    result.retainedDeclarations = flags & kInlineSuffix ? input.word() : 0;
    const auto count = input.word();
    if (count > input.remainder().size() / 8 || count > UINT32_MAX - result.retainedDeclarations) return false;
    if constexpr (Collect) result.declarations.reserve(count);
    for (uint32_t at = 0; at < count; ++at) {
      const auto name = input.text();
      const auto kind = input.word();
      if (name.empty() || kind > 2) return false;
      InlineDeclaration declaration{name};
      if (kind == 1) declaration.value = input.number();
      else declaration.value = input.text();
      declaration.important = kind == 2;
      if (!input.valid) return false;
      if constexpr (Collect) result.declarations.push_back(declaration);
    }
  }
  if (flags & kListen) result.listen = {input.word(), input.word(), input.word()};
  if (flags & kState) result.hostFocus = input.word();
  if (!input.valid || !input.remainder().empty() || ((flags & kTag) && result.tag.empty())) return false;
  return true;
}

Node styleNode(CssHost& host, int slot) {
  return slot < 0 ? Node{} : Node{uint32_t(slot), host.generation(slot)};
}

std::string_view attribute(const StyleDocument& document, const Element& element, std::string_view key) {
  for (const auto& attr : element.attributes)
    if (document.atoms().text(element.html ? attr.key : attr.name) == key)
      return attr.text();
  return {};
}

bool hasAttribute(const StyleDocument& document, const Element& element, std::string_view key) {
  for (const auto& attr : element.attributes)
    if (document.atoms().text(element.html ? attr.key : attr.name) == key) return true;
  return false;
}

std::string_view htmlDirection(const StyleDocument& document, const Element& element) {
  if (!element.html) return {};
  const auto direction = attribute(document, element, "dir");
  for (std::string_view keyword : {"ltr", "rtl", "auto"})
    if (cssEqual(direction, keyword)) return keyword;
  return {};
}

bool automaticDirection(const StyleDocument& document, const Element& element, std::string_view direction) {
  const auto tag = document.atoms().text(element.tag);
  return (direction == "auto" && tag != "input" && tag != "textarea") ||
      (direction.empty() && element.html && tag == "bdi");
}

bool directionBoundary(const StyleDocument& document, const Element& element) {
  if (element.generated != GeneratedPseudo::None) return true;
  if (!element.html) return false;
  const auto tag = document.atoms().text(element.tag);
  return tag == "bdi" || tag == "script" || tag == "style" || tag == "textarea" ||
      !htmlDirection(document, element).empty();
}

std::string_view strongDirection(std::string_view text) {
  for (size_t index = 0; index < text.size();) {
    UChar32 codepoint;
    U8_NEXT(text.data(), index, text.size(), codepoint);
    const auto direction = u_charDirection(codepoint);
    if (direction == U_LEFT_TO_RIGHT) return "ltr";
    if (direction == U_RIGHT_TO_LEFT || direction == U_RIGHT_TO_LEFT_ARABIC) return "rtl";
  }
  return {};
}

bool onlyCollapsibleWhitespace(std::string_view text) {
  return text.find_first_not_of(" \t\r\n\f") == std::string_view::npos;
}

}  // namespace

namespace {
class PendingSlots {
 public:
  void insert(int slot) {
    const size_t index = static_cast<size_t>(slot);
    if (index >= indices_.size()) indices_.resize(index + 1, -1);
    if (indices_[index] >= 0) return;
    indices_[index] = static_cast<int>(slots_.size());
    slots_.push_back(slot);
  }
  void erase(int slot) {
    if (slot < 0 || static_cast<size_t>(slot) >= indices_.size()) return;
    const auto index = indices_[slot];
    if (index < 0) return;
    slots_[index] = slots_.back();
    indices_[slots_[index]] = index;
    slots_.pop_back();
    indices_[slot] = -1;
  }
  void clear() {
    for (const int slot : slots_) indices_[slot] = -1;
    slots_.clear();
  }
  bool empty() const { return slots_.empty(); }
  auto begin() const { return slots_.begin(); }
  auto end() const { return slots_.end(); }
 private:
  std::vector<int> indices_;
  std::vector<int> slots_;
};
}  // namespace

struct peach_core_impl::CssStyle {
  ValueResolver values;
  StyleDocument document{[](void* context, const SheetChunk& chunk, bool added) {
    if (!added) static_cast<CssStyle*>(context)->values.retireBlocks(chunk);
  }, this};
  static_assert(std::size(kDomAttributeNames) <= 64);
  const std::vector<uint8_t> domAttributeSlots = [&] {
    std::vector<uint8_t> slots;
    for (uint8_t index = 0; index < std::size(kDomAttributeNames); ++index) {
      const auto atom = document.atoms().intern(kDomAttributeNames[index]);
      if (atom >= slots.size()) slots.resize(atom + 1, UINT8_MAX);
      slots[atom] = index;
    }
    return slots;
  }();
  StyleQueries queries{document};
  CssAnimations animations;
  CssTransitions transitions;
  CssMotionEvents motionEvents;
  void motions(int slot, std::vector<CssMotion>& out) const {
    transitions.motions(slot, out);
    animations.motions(slot, queries, out);
  }
  CssVectors vectors;
  // the elements whose color a transition or animation moves, with the color their contents last took
  std::unordered_map<int, std::optional<Color>> movingColors;
  CssViewport viewport;
  PendingSlots changedParents, changedStyleParents;
  struct Owner { int slot, after; };
  std::unordered_map<int, Owner> owners;
  std::unordered_map<int, std::vector<int>> owned;
  PendingSlots textParents;
  int restyledViewport = -1;
  std::unordered_set<int> automaticDirectionNodes;
  struct FirstLetter { Node source, box; };
  std::unordered_map<int, FirstLetter> firstLetters;
  // counterSources: the elements that change a counter, by a counter property or as a list item
  std::unordered_set<int> counterReaders, counterSources;
  std::unordered_set<int> inertNodes;
  std::unordered_set<int> skipTransitions;
  // by slot, CssState::seen when its element was first styled. until that rises the element has no
  // earlier style to change from
  std::vector<uint32_t> firstStyled;
  std::vector<CssMotion> motionScratch;
  // the React handlers and host focus flags each HTML element's record last carried
  struct DomFacts {
    DomReactListen listen;
    DomHostFocus hostFocus = 0;
  };
  std::unordered_map<int, DomFacts> domFacts;
  // adopted elements whose role depends on their ancestors, derived again once
  // the batch has linked every parent
  std::vector<int> ancestorRoles;
  std::map<int, std::shared_ptr<const std::string>> viewTransitionNames;
  struct AnchorPlacement {
    std::array<std::optional<double>, 4> insets;
    int parent;
    uint8_t flip;
    bool placesInsets = false;
    std::array<std::optional<double>, kAnchorSizes.size()> sizes{};
    bool operator==(const AnchorPlacement&) const = default;
  };
  std::unordered_map<int, std::optional<AnchorPlacement>> anchors;
  std::unordered_map<int, std::shared_ptr<const ComputedStyle>> textNodes;
  // an element links to its first styled text child, a text leaf to its next styled text sibling.
  std::vector<int> textLinks;
  int nextText(int slot) const {
    return size_t(slot) < textLinks.size() ? textLinks[slot] : -1;
  }
  ElementInput elementInput{};
  std::vector<Node> children, retired;
  std::vector<int> animationChanges, transformChanges;
  Records transformPresentation, filteredModel, filterPresentation;
  std::vector<QueryElement> sizeReaders;
  uint64_t animationRevision = 0;
  uint64_t counterTopology = 0;
  bool countersMoved = false;
  bool sheetsChanged = false;
  int virtualBody = -1;
};

namespace {
using MotionTransforms = std::array<std::optional<TransformRecords>, kTransformProperties.size()>;

MotionTransforms motionTransforms(const CssStyle& style, int slot) {
  MotionTransforms result;
  for (size_t group = 0; group < result.size(); ++group) {
    result[group] = style.transitions.transforms(slot, group);
    if (!result[group]) result[group] = style.animations.transforms(slot, group);
  }
  return result;
}

void appendTransformPresentation(const ComputedStyle& computed, const MotionTransforms& motion, Records& records) {
  for (size_t group = 0; group < motion.size(); ++group) {
    const auto entries = motion[group].value_or(transformEntries(computed.transforms[group]));
    records.insert(records.end(), entries.begin(), entries.end());
  }
}

void applyTransformPresentation(CssHost& host, int slot, const ComputedStyle& computed,
                                bool& layout, bool& transform) {
  auto& style = *host.style;
  if (style.vectors.isShape(slot)) return style.vectors.setAnimatedTransforms(slot, motionTransforms(style, slot));
  auto& records = style.transformPresentation;
  records.clear();
  appendTransformPresentation(computed, motionTransforms(style, slot), records);
  if (records.empty()) records.push_back({PEACH_FIELD_transform, PEACH_STYLE_UNSET, {}});
  host.apply(slot, records, layout, transform);
}

CssStyle& ensureDocument(CssHost& host) {
  if (!host.style) {
    host.style = new CssStyle;
    auto& style = *host.style;
    style.sheetsChanged = style.document.addSheet(UINT32_MAX - 1, 0, kUserAgentCSS, CascadeOrigin::UserAgent);
    if (host.device().personality == PEACH_PERSONALITY_NONE)
      style.sheetsChanged |= style.document.addSheet(UINT32_MAX, 0, kDesktopUserAgentCSS, CascadeOrigin::UserAgent);
    const int root = host.container();
    style.document.adopt(styleNode(host, root), "html");
    style.changedParents.insert(root);
  }
  return *host.style;
}

int documentParent(CssHost& host, const CssStyle& style, int slot) {
  const auto owner = style.owners.empty() ? style.owners.end() : style.owners.find(slot);
  return owner == style.owners.end() ? host.parent(slot) : owner->second.slot;
}

// the child of `parent` after `slot`, or its first after -1. an owned popup follows the sibling
// it names, and one that names no child of `parent` comes last
int documentNext(CssHost& host, const CssStyle& style, int parent, int slot) {
  if (style.owners.empty()) return slot < 0 ? host.firstChild(parent) : host.nextSibling(slot);
  const auto found = style.owned.find(parent);
  const auto popups = found == style.owned.end() ? std::span<const int>{} : std::span(found->second);
  const auto last = [&](int popup) {
    const int after = style.owners.at(popup).after;
    return after >= 0 && (!host.live(after) || documentParent(host, style, after) != parent);
  };
  for (const int popup : popups)
    if (style.owners.at(popup).after == slot) return popup;
  auto from = std::ranges::find(popups, slot);
  while (from != popups.end() && !last(slot)) {
    slot = style.owners.at(slot).after;
    from = std::ranges::find(popups, slot);
  }
  if (from == popups.end()) {
    int next = slot < 0 ? host.firstChild(parent) : host.nextSibling(slot);
    while (next >= 0 && style.owners.contains(next)) next = host.nextSibling(next);
    if (next >= 0) return next;
    from = popups.begin();
  } else ++from;
  from = std::find_if(from, popups.end(), last);
  return from == popups.end() ? -1 : *from;
}

std::string_view containedDirection(CssHost& host, const CssStyle& style, int root) {
  using namespace peach_scene;
  const auto& document = style.document;
  int slot = documentNext(host, style, root, -1);
  while (slot >= 0) {
    const auto* element = document.elementAt(slot);
    if (host.kind(slot) == PEACH_NODE_TEXT &&
        !host.generated(slot)) {
      if (const auto direction = strongDirection(host.text(slot)); !direction.empty()) return direction;
    }
    if (const int first = documentNext(host, style, slot, -1);
        first >= 0 && (!element || !directionBoundary(document, *element))) {
      slot = first;
      continue;
    }
    int next = -1;
    while (slot != root && next < 0) {
      const int parent = documentParent(host, style, slot);
      next = documentNext(host, style, parent, slot);
      slot = next < 0 ? parent : next;
    }
    if (slot == root) break;
  }
  return "ltr";
}

void collectStyleChildren(CssHost& host, CssStyle& style, int slot, int parent,
                          int& lastText, bool& hasText) {
  for (int child = documentNext(host, style, slot, -1); child >= 0;
       child = documentNext(host, style, slot, child)) {
    const auto handle = styleNode(host, child);
    if (const auto* element = style.document.element(handle)) {
      if (element->generated == GeneratedPseudo::None && !style.vectors.isShape(child) &&
          (parent != style.virtualBody || style.document.atoms().text(element->tag) != "html"))
        style.children.push_back(handle);
    } else if (slot == parent && host.kind(child) == PEACH_NODE_TEXT) {
      hasText |= !host.text(child).empty();
      if (style.textNodes.contains(child)) {
        auto& links = style.textLinks;
        const size_t size = size_t(std::max(lastText, child)) + 1;
        if (links.size() < size) links.resize(size, -1);
        links[lastText] = child;
        lastText = child;
      }
    } else {
      // native hosts have layout nodes but do not participate in css ancestry
      collectStyleChildren(host, style, child, parent, lastText, hasText);
    }
  }
}

void adoptChildren(CssHost& host, CssStyle& style, int slot) {
  const auto node = styleNode(host, slot);
  const auto* parent = style.document.element(node);
  if (!parent || (!parent->html && parent->generated != GeneratedPseudo::Placeholder &&
                  parent->generated != GeneratedPseudo::FirstLetter)) return;
  style.children.clear();
  int lastText = slot;
  bool hasText = false;
  collectStyleChildren(host, style, slot, slot, lastText, hasText);
  if (size_t(lastText) < style.textLinks.size()) style.textLinks[lastText] = -1;
  if (lastText == slot) style.textParents.erase(slot);
  else style.textParents.insert(slot);
  style.document.children(node, style.children, hasText);
  for (const auto handle : style.children) {
    const auto* child = style.document.element(handle);
    if (!child->html) continue;
    const auto tag = style.document.atoms().text(child->tag);
    if (tag == "header" || tag == "footer" || tag == "aside") style.ancestorRoles.push_back(handle.slot);
  }
}

void deriveDomElement(CssHost& host, CssStyle& style, int slot);

int displayOf(const ComputedStyle* style) {
  if (!style) return -1;
  const auto* entry = style->entry(StyleGroup::Box, PEACH_FIELD_display);
  return entry ? static_cast<int>(entry->value[0]) : -1;
}

bool setGeneratedText(CssHost& host, CssStyle& style, int slot, std::string_view content);

// a changed native host has no css element, so its nearest element ancestor adopts again
void adoptChangedChildren(CssHost& host, CssStyle& style) {
  for (int slot : style.changedParents) {
    if (!host.live(slot)) continue;
    if (!style.automaticDirectionNodes.empty()) {
      for (int at = slot; at >= 0; at = documentParent(host, style, at)) {
        const auto* element = style.document.elementAt(at);
        if (!element) continue;
        if (style.automaticDirectionNodes.contains(at)) style.document.invalidate(element->node, false);
        if (directionBoundary(style.document, *element)) break;
      }
    }
    while (slot >= 0 && !style.document.element(styleNode(host, slot)))
      slot = host.parent(slot);
    if (slot >= 0) style.changedStyleParents.insert(slot);
  }
  style.changedParents.clear();
  for (const int slot : style.changedStyleParents) adoptChildren(host, style, slot);
  style.changedStyleParents.clear();
  for (const int slot : style.ancestorRoles) deriveDomElement(host, style, slot);
  style.ancestorRoles.clear();
  style.document.retireBatch(style.retired);
  style.retired.clear();
}

bool syncGenerated(CssHost& host, CssStyle& style, std::span<const Node> dirty, bool markers = false) {
  if (dirty.empty()) return false;
  std::vector<CssGeneratedEdit> edits;
  static constexpr GeneratedPseudo content[]{GeneratedPseudo::Before, GeneratedPseudo::After, GeneratedPseudo::Placeholder};
  static constexpr GeneratedPseudo marker[]{GeneratedPseudo::Marker};
  bool changed = false;
  for (const auto origin : dirty) {
    const auto kind = host.kind(origin.slot);
    const bool container = kind == PEACH_NODE_BOX || kind == PEACH_NODE_SCROLL;
    if (!container && (markers || kind != PEACH_NODE_LEAF)) continue;
    const auto* originElement = style.document.element(origin);
    if (!originElement->html || style.document.isRnTag(originElement->tag)) continue;
    const auto existing = style.document.generatedChildren(origin);
    for (const auto pseudo : markers ? std::span(marker) : std::span<const GeneratedPseudo>(content)) {
      const bool isPlaceholder = pseudo == GeneratedPseudo::Placeholder;
      if (!container && !isPlaceholder) continue;
      const auto current = existing.empty() ? Node{} : existing[size_t(pseudo) - 1];
      const auto placeholder = isPlaceholder ? style.document.placeholder(origin) : std::string_view{};
      const bool needs = markers ? displayOf(style.document.element(origin)->computed.get()) == PEACH_ENUM_display_list_item :
          isPlaceholder ? !placeholder.empty() && host.generatesPlaceholder(origin.slot, container) :
          style.document.needsGenerated(origin, pseudo);
      if (needs == bool(current)) {
        if (isPlaceholder && current)
          changed |= setGeneratedText(host, style, current.slot, placeholder);
        continue;
      }
      changed = true;
      if (!needs) {
        edits.push_back({pseudo, int(origin.slot), -1, int(current.slot)});
        continue;
      }
      int first = host.firstChild(origin.slot);
      if (pseudo == GeneratedPseudo::Before && first >= 0 && !existing.empty() &&
          existing[size_t(GeneratedPseudo::Marker) - 1].slot == first)
        first = host.nextSibling(first);
      edits.push_back({pseudo, int(origin.slot), pseudo == GeneratedPseudo::After ? -1 : first, -1});
    }
  }
  if (!changed || !host.commitGenerated(edits)) return false;
  for (const auto& edit : edits) {
    if (edit.remove >= 0) continue;
    const auto origin = styleNode(host, edit.origin);
    style.document.adoptGenerated(styleNode(host, edit.box), origin, edit.pseudo);
    style.textNodes.try_emplace(edit.text);
    if (edit.pseudo == GeneratedPseudo::Placeholder) {
      if (style.document.atoms().text(style.document.element(origin)->tag) == "input")
        host.setSingleLinePlaceholder(edit.box);
      setGeneratedText(host, style, edit.box, style.document.placeholder(origin));
    }
  }
  return true;
}

bool setGeneratedText(CssHost& host, CssStyle& style, int slot, std::string_view content) {
  if (!host.setGeneratedText(host.firstChild(slot), content)) return false;
  style.textParents.insert(slot);
  return true;
}

// selectors level 3 includes punctuation adjoining the first typographic unit.
std::pair<size_t, size_t> firstLetterRange(std::string_view text) {
  const size_t start = text.find_first_not_of(" \t\n\r\f");
  if (start == std::string_view::npos) return {};
  const auto punctuation = [](UChar32 codepoint) {
    const auto category = u_charType(codepoint);
    return category == U_START_PUNCTUATION || category == U_END_PUNCTUATION ||
        category == U_INITIAL_PUNCTUATION || category == U_FINAL_PUNCTUATION ||
        category == U_OTHER_PUNCTUATION;
  };
  size_t end = start;
  UChar32 codepoint;
  while (end < text.size()) {
    const size_t before = end;
    U8_NEXT(text.data(), end, text.size(), codepoint);
    if (punctuation(codepoint)) continue;
    if (u_isUWhiteSpace(codepoint)) return {};
    if (codepoint >= 0x80 || (end < text.size() && uint8_t(text[end]) >= 0x80)) {
      UErrorCode status = U_ZERO_ERROR;
      UText input = UTEXT_INITIALIZER;
      auto* iterator = ubrk_open(UBRK_CHARACTER, "und", nullptr, 0, &status);
      if (U_SUCCESS(status)) {
        utext_openUTF8(&input, text.data(), text.size(), &status);
        ubrk_setUText(iterator, &input, &status);
        if (U_SUCCESS(status)) {
          const int32_t next = ubrk_following(iterator, before);
          if (next != UBRK_DONE) end = next;
        }
      }
      ubrk_close(iterator);
      utext_close(&input);
    }
    while (end < text.size()) {
      size_t next = end;
      U8_NEXT(text.data(), next, text.size(), codepoint);
      if (!punctuation(codepoint)) break;
      end = next;
    }
    return {start, end};
  }
  return {};
}

int firstLetterSource(CssHost& host, const StyleDocument& document, int root) {
  for (int child = host.firstChild(root); child >= 0; child = host.nextSibling(child)) {
    if (host.kind(child) == PEACH_NODE_TEXT) {
      if (!onlyCollapsibleWhitespace(host.text(child))) return child;
      continue;
    }
    const auto* element = document.elementAt(child);
    if (!element || element->generated == GeneratedPseudo::FirstLetter ||
        element->generated == GeneratedPseudo::Marker) continue;
    const auto* computed = element->computed.get();
    const int display = displayOf(computed);
    if (display == PEACH_ENUM_display_none) continue;
    if (computed) {
      const auto* floating = computed->entry(StyleGroup::Box, PEACH_FIELD_float);
      const auto* position = computed->entry(StyleGroup::Box, PEACH_FIELD_position);
      if ((floating && floating->value[0]) ||
          (position && (position->value[0] == PEACH_ENUM_position_absolute ||
                        position->value[0] == PEACH_ENUM_position_fixed))) continue;
    }
    if (display != PEACH_ENUM_display_inline && display != PEACH_ENUM_display_contents) return -2;
    if (document.atoms().text(element->tag) == "br" || host.kind(child) != PEACH_NODE_BOX) return -2;
    if (const int source = firstLetterSource(host, document, child); source != -1) return source;
  }
  return -1;
}

bool syncFirstLetters(CssHost& host, CssStyle& style, StyleInputs inputs) {
  constexpr auto pseudo = GeneratedPseudo::FirstLetter;
  const bool active = style.document.hasGeneratedRules(pseudo);
  if (!active && style.firstLetters.empty()) return false;
  auto previous = style.firstLetters;
  std::unordered_map<int, CssStyle::FirstLetter> next;
  std::vector<CssGeneratedEdit> edits;
  std::unordered_set<int> used;
  struct Pending {
    Node source;
    size_t start, end;
  };
  std::unordered_map<int, Pending> pending;
  if (active) {
    std::vector<int> nodes{host.container()};
    for (size_t i = 0; i < nodes.size(); ++i)
      for (int child = host.firstChild(nodes[i]); child >= 0; child = host.nextSibling(child))
        if (host.kind(child) == PEACH_NODE_BOX || host.kind(child) == PEACH_NODE_SCROLL)
          nodes.push_back(child);
    for (auto it = nodes.rbegin(); it != nodes.rend(); ++it) {
      const int slot = *it;
      const auto* element = style.document.elementAt(slot);
      if (!element || !element->html || element->generated != GeneratedPseudo::None) continue;
      const int display = displayOf(element->computed.get());
      if (display != PEACH_ENUM_display_block && display != PEACH_ENUM_display_flow_root &&
          display != PEACH_ENUM_display_inline_block && display != PEACH_ENUM_display_list_item &&
          display != PEACH_ENUM_display_table_cell) continue;
      const auto computed = style.queries.computePseudo(element->node, pseudo, StyleHints{.tag = "span"},
                                                       style.values, inputs);
      const auto* initial = computed ? computed->entry(StyleGroup::Box, PEACH_FIELD_initialLetter) : nullptr;
      if (!initial || initial->unit == PEACH_STYLE_UNSET) continue;
      const int source = firstLetterSource(host, style.document, slot);
      if (source < 0 || used.contains(source)) continue;
      const auto [start, end] = firstLetterRange(host.text(source));
      if (end == 0) continue;
      const Node sourceNode = styleNode(host, source);
      used.insert(source);
      pending.emplace(slot, Pending{sourceNode, start, end});
      const auto found = previous.find(slot);
      if (found != previous.end() && found->second.source == sourceNode &&
          host.live(found->second.box.slot) && styleNode(host, found->second.box.slot) == found->second.box &&
          host.parent(found->second.box.slot) == host.parent(source) &&
          host.nextSibling(found->second.box.slot) == source) {
        next.emplace(slot, CssStyle::FirstLetter{sourceNode, found->second.box});
        previous.erase(found);
      }
    }
  }
  for (const auto& [origin, old] : previous)
    if (host.live(old.box.slot) && styleNode(host, old.box.slot) == old.box)
      edits.push_back({pseudo, origin, -1, int(old.box.slot)});
  for (const auto& [origin, letter] : pending)
    if (!next.contains(origin))
      edits.push_back({pseudo, origin, int(letter.source.slot), -1, -1, -1,
                       host.parent(letter.source.slot)});
  if (!edits.empty() && !host.commitGenerated(edits)) return false;
  for (const auto& edit : edits) {
    if (edit.remove >= 0) continue;
    const auto& letter = pending.at(edit.origin);
    const auto origin = styleNode(host, edit.origin);
    const auto box = styleNode(host, edit.box);
    style.document.adoptGenerated(box, origin, pseudo);
    style.textNodes.try_emplace(edit.text);
    next.emplace(edit.origin, CssStyle::FirstLetter{letter.source, box});
  }
  bool changed = !edits.empty();
  for (const auto& [origin, old] : previous)
    if (!used.contains(old.source.slot) && host.live(old.source.slot) &&
        styleNode(host, old.source.slot) == old.source) {
      if (peach_layout::setInitialLetterTextStart(old.source.slot, 0)) {
        host.layoutChanged(old.source.slot);
        changed = true;
      }
    }
  for (const auto& [origin, first] : next) {
    const auto& letter = pending.at(origin);
    const auto text = host.text(first.source.slot).substr(letter.start, letter.end - letter.start);
    changed |= setGeneratedText(host, style, first.box.slot, text);
    if (peach_layout::setInitialLetterTextStart(first.source.slot, letter.end)) {
      host.layoutChanged(first.source.slot);
      changed = true;
    }
  }
  style.firstLetters = std::move(next);
  return changed;
}

bool syncCounters(CssHost& host, CssStyle& style) {
  struct Value {
    std::string_view name;
    int parent;
    int32_t number;
  };
  struct Scope {
    int parent, next;
    size_t inherited;
  };
  std::vector<Value> values;
  std::vector<Scope> scopes{{-1, host.container(), 0}};
  const auto find = [&](std::string_view name) {
    return std::ranges::find(values | std::views::reverse, name, &Value::name);
  };
  // a branch holding no reader and no source changes no counter and shows none
  std::unordered_set<int> paths;
  for (const auto* slots : {&style.counterReaders, &style.counterSources})
    for (const int slot : *slots)
      for (int at = slot; at >= 0 && paths.insert(at).second; at = documentParent(host, style, at)) {}
  bool changed = false;
  while (!scopes.empty()) {
    auto& scope = scopes.back();
    if (scope.next < 0) {
      values.resize(scope.inherited);
      scopes.pop_back();
      continue;
    }
    const int slot = scope.next;
    scope.next = scope.parent < 0 ? -1 : documentNext(host, style, scope.parent, slot);
    if (!paths.contains(slot)) continue;
    const auto* element = style.document.elementAt(slot);
    const auto* computed = element ? element->computed.get() : nullptr;
    const int display = displayOf(computed);
    if (display == PEACH_ENUM_display_none) continue;
    if (computed) {
      for (const auto property : {CounterProperty::Reset, CounterProperty::Increment, CounterProperty::Set}) {
        const auto changes = computed->counters ?
            std::span<const CounterChange>((*computed->counters)[size_t(property)]) : std::span<const CounterChange>{};
        if (property == CounterProperty::Increment && display == PEACH_ENUM_display_list_item &&
            std::ranges::find(changes, "list-item", &CounterChange::name) == changes.end()) {
          const auto count = find("list-item");
          if (count == values.rend()) values.push_back({"list-item", scope.parent, 1});
          else if (count->number < INT32_MAX) ++count->number;
        }
        for (const auto& change : changes) {
          auto counter = find(change.name);
          if (property == CounterProperty::Reset || counter == values.rend()) {
            if (counter != values.rend() && counter->parent == scope.parent)
              values.erase(std::prev(counter.base()));
            values.push_back({change.name, scope.parent, change.value});
          } else if (property == CounterProperty::Set) {
            counter->number = change.value;
          } else {
            const int64_t sum = int64_t(counter->number) + change.value;
            counter->number = static_cast<int32_t>(std::clamp(sum, int64_t(INT32_MIN), int64_t(INT32_MAX)));
          }
        }
      }
    }
    if (style.counterReaders.contains(slot)) {
      std::string text;
      for (const auto& part : computed->generatedContent->counted) {
        if (const auto* literal = std::get_if<std::string>(&part)) {
          text += *literal;
          continue;
        }
        const auto& reference = std::get<CounterReference>(part);
        auto counter = find(reference.name);
        if (counter == values.rend()) {
          values.push_back({reference.name, scope.parent, 0});
          counter = values.rbegin();
        }
        if (reference.separator) {
          bool separated = false;
          for (const auto& item : values) {
            if (item.name != reference.name) continue;
            if (separated) text += *reference.separator;
            text += formatCounter(item.number, reference.style);
            separated = true;
          }
        } else text += formatCounter(counter->number, reference.style);
      }
      changed |= setGeneratedText(host, style, slot, text);
    }
    if (const int first = documentNext(host, style, slot, -1); first >= 0)
      scopes.push_back({slot, first, values.size()});
  }
  style.counterTopology = host.topologyRevision();
  style.countersMoved = false;
  return changed;
}

void markTextParents(CssStyle& style, const Element& element, bool throughContents) {
  if (style.nextText(element.node.slot) >= 0) style.textParents.insert(element.node.slot);
  if (!throughContents) return;
  for (auto child = style.document.elementAt(element.first); child;
       child = style.document.elementAt(child->next))
    if (displayOf(child->computed.get()) == PEACH_ENUM_display_contents)
      markTextParents(style, *child, true);
}

Records sampledProperties(const CssStyle& style, int slot, double time) {
  Records sampled;
  for (const auto& entry : style.animations.sampled(slot)) {
    // filter samples index the painter's effect lists.
    if (entry.field != PEACH_FIELD_filter && entry.field != PEACH_FIELD_backdropFilter)
      sampled.push_back(entry);
  }
  style.transitions.overlaySampled(slot, time, sampled);
  return sampled;
}

Color colorOf(const ComputedStyle& computed) {
  const auto* color = computed.entry(StyleGroup::Inherited, PEACH_FIELD_color);
  return color ? Color{color->value[0], color->value[1], color->value[2], color->value[3]} : Color{0, 0, 0, 1};
}

// gives a moving color to what the element itself draws in currentColor and to everything that inherits it
void passColor(CssHost& host, CssStyle& style, const Element& element, const std::optional<Color>& moving,
               bool own, const Records& sampled, bool& layout, bool& transform) {
  const auto& computed = *element.computed;
  const int slot = element.node.slot;
  const Color color = moving.value_or(colorOf(computed));
  Records records;
  if (!own) records.push_back({PEACH_FIELD_color, PEACH_STYLE_NUMBER, {color[0], color[1], color[2], color[3]}});
  if (computed.paintColors) {
    const auto& text = computed.text();
    const bool dark = text.followsColorSchemePreference() ? cssQueryEnvironment(host).dark : (text.schemes & 4) != 0;
    for (const auto& [field, value] : *computed.paintColors) {
      if (value.currentColorExpression.empty() ||
          std::ranges::find(sampled, field, &peach_style_entry::field) != sampled.end()) continue;
      uint32_t reads = 0;
      if (const auto paint = resolveColor(value.currentColorExpression, color, dark, reads))
        records.push_back({field, PEACH_STYLE_NUMBER, {(*paint)[0], (*paint)[1], (*paint)[2], (*paint)[3]}});
    }
  }
  if (element.html) {
    std::ranges::sort(records, {}, &peach_style_entry::field);
    if (!records.empty()) host.apply(slot, records, layout, transform);
  } else style.vectors.setAnimatedColor(slot, moving);
  const peach_style_entry text[]{{PEACH_FIELD_color, PEACH_STYLE_NUMBER, {color[0], color[1], color[2], color[3]}}};
  for (int child = style.nextText(slot); child >= 0; child = style.nextText(child))
    host.apply(child, text, layout, transform);
  for (const auto* child = style.document.elementAt(element.first); child; child = style.document.elementAt(child->next))
    if (child->computed && !child->computed->declaresColor && !style.movingColors.contains(child->node.slot) &&
        colorOf(*child->computed) == colorOf(computed))
      passColor(host, style, *child, moving, false, {}, layout, transform);
}

void passMovingColors(CssHost& host, CssStyle& style, double time, bool restyled, bool& layout, bool& transform) {
  std::erase_if(style.movingColors, [&](auto& entry) {
    auto& [slot, last] = entry;
    const auto* element = style.document.elementAt(slot);
    if (!element || !element->computed) return true;
    const auto sampled = sampledProperties(style, slot, time);
    const auto found = std::ranges::find(sampled, uint32_t(PEACH_FIELD_color), &peach_style_entry::field);
    const auto moving = found == sampled.end() ? std::nullopt
        : std::optional(Color{found->value[0], found->value[1], found->value[2], found->value[3]});
    if (restyled || moving != last) passColor(host, style, *element, moving, true, sampled, layout, transform);
    last = moving;
    return !style.animations.moves(slot, PEACH_FIELD_color) && !style.transitions.moves(slot, PEACH_FIELD_color);
  });
}
}  // namespace

void CssHost::apply(int slot, std::span<const peach_style_entry> entries, bool& layout, bool& transform,
                    const std::shared_ptr<const ComputedStyle>& initial) {
  const auto first = entries.empty() ? 0 : entries.front().field;
  if ((first == PEACH_FIELD_strokeDashoffset || first == PEACH_FIELD_opacity || first == PEACH_FIELD_color) &&
      drawnBySvg(slot)) {
    for (const auto& entry : entries) {
      const bool set = entry.unit != PEACH_STYLE_UNSET;
      if (entry.field == PEACH_FIELD_strokeDashoffset)
        style->vectors.setAnimatedDashOffset(slot,
            set ? std::optional(LengthPair{entry.value[0], entry.value[1], entry.value[1] != 0}) : std::nullopt,
            &VectorPresentation::transition);
      else if (entry.field == PEACH_FIELD_opacity)
        style->vectors.setAnimatedOpacity(slot, set ? std::optional(entry.value[0]) : std::nullopt);
    }
    return;
  }
  peach_layout::applyCssLengthCalculations(slot, entries);
  applyEntries(slot, entries, layout, transform, initial);
}

bool CssHost::drawnBySvg(int slot) const { return style && style->vectors.isShape(slot); }

void CssHost::setAnimatedDashOffset(int slot, const std::optional<LengthPair>& offset) {
  if (style) style->vectors.setAnimatedDashOffset(slot, offset);
}

void peach_core_impl::cssStyleDestroy(CssHost& host) {
  delete host.style;
  host.style = nullptr;
}

static void disown(CssStyle& style, int slot) {
  const auto found = style.owners.find(slot);
  if (found == style.owners.end()) return;
  const auto siblings = style.owned.find(found->second.slot);
  std::erase(siblings->second, slot);
  if (siblings->second.empty()) style.owned.erase(siblings);
  style.owners.erase(found);
}

void peach_core_impl::cssStyleRetire(CssHost& host, int slot) {
  peach_layout::retireCssElement(slot);
  if (!host.state.snapStyles.empty()) host.state.snapStyles.erase(slot);
  if (auto* style = host.style) {
    const auto node = styleNode(host, slot);
    if (!style->changedParents.empty()) style->changedParents.erase(slot);
    if (!style->changedStyleParents.empty()) style->changedStyleParents.erase(slot);
    if (!style->automaticDirectionNodes.empty()) style->automaticDirectionNodes.erase(slot);
    if (!style->counterReaders.empty()) style->counterReaders.erase(slot);
    if (!style->counterSources.empty()) style->counterSources.erase(slot);
    if (!style->inertNodes.empty()) style->inertNodes.erase(slot);
    if (!style->skipTransitions.empty()) style->skipTransitions.erase(slot);
    if (const auto found = style->domFacts.find(slot); found != style->domFacts.end()) {
      if (((found->second.listen.capture | found->second.listen.bubble) & (1u << PEACH_DOM_MOTION)) &&
          style->motionEvents.listenersChanged()) {
        host.requestFrame();
      }
      style->domFacts.erase(found);
    }
    if (!style->viewTransitionNames.empty()) style->viewTransitionNames.erase(slot);
    if (!style->anchors.empty()) style->anchors.erase(slot);
    if (style->virtualBody == slot) style->virtualBody = -1;
    if (!style->textParents.empty()) style->textParents.erase(slot);
    if (!style->textNodes.empty()) style->textNodes.erase(slot);
    if (size_t(slot) < style->textLinks.size()) style->textLinks[slot] = -1;
    style->queries.retire(node);
    style->animations.retire(slot, style->values);
    style->transitions.retire(slot);
    if (!style->movingColors.empty()) style->movingColors.erase(slot);
    if (!style->owners.empty()) {
      disown(*style, slot);
      if (const auto owned = style->owned.find(slot); owned != style->owned.end()) {
        for (const int child : owned->second) style->owners.erase(child);
        style->owned.erase(owned);
      }
    }
    style->motionEvents.retire(slot);
    style->vectors.retire(slot);
    if (auto* element = style->document.element(node)) {
      element->retiring = true;
      style->retired.push_back(node);
    }
  }
}

void peach_core_impl::cssStyleExcludeRetiringBranch(CssHost& host, int slot) {
  if (host.style)
    if (auto* element = host.style->document.element(styleNode(host, slot)))
      element->retiring = true;
}

void peach_core_impl::cssStyleResetSubtree(CssHost& host, int root) {
  auto* style = host.style;
  if (!style || root < 0) return;
  style->document.clearInteractionInSubtree(static_cast<Slot>(root));
  bool layout = false, transform = false;
  std::vector<int> stack{root};
  while (!stack.empty()) {
    const int slot = stack.back();
    stack.pop_back();
    if (style->transitions.cancel(host, slot, layout, transform)) {
      if (const auto* element = style->document.elementAt(slot); element && element->computed)
        applyTransformPresentation(host, slot, *element->computed, layout, transform);
    }
    if (const auto* el = style->document.elementAt(slot); el && el->computed)
      style->skipTransitions.insert(slot);
    for (int child = host.firstChild(slot); child >= 0; child = host.nextSibling(child))
      stack.push_back(child);
  }
  if (layout || transform) host.finishRestyle(layout, transform);
}

void peach_core_impl::cssStyleChildren(CssHost& host, int slot) {
  if (host.style && slot >= 0) host.style->changedParents.insert(slot);
}

void peach_core_impl::cssStyleOwner(CssHost& host, int slot, int owner, int after) {
  if (owner < 0 && (!host.style || !host.style->owners.contains(slot))) return;
  auto& style = ensureDocument(host);
  if (const auto found = style.owners.find(slot); found != style.owners.end()) {
    if (found->second.slot == owner && found->second.after == after) return;
    cssStyleChildren(host, found->second.slot);
    disown(style, slot);
  }
  style.countersMoved = true;
  if (owner >= 0) {
    style.owners[slot] = {owner, after};
    style.owned[owner].push_back(slot);
    cssStyleChildren(host, owner);
  }
  cssStyleChildren(host, host.parent(slot));
}

bool peach_core_impl::cssTextRequiresRestyle(CssHost& host, int slot, std::string_view next) {
  const auto* style = host.style;
  if (!style) return false;
  const auto previous = host.text(slot);
  if (previous != next && style->document.hasGeneratedRules(GeneratedPseudo::FirstLetter)) return true;
  return previous.empty() != next.empty() ||
      (style->textNodes.contains(slot) &&
       onlyCollapsibleWhitespace(previous) != onlyCollapsibleWhitespace(next)) ||
      (!style->automaticDirectionNodes.empty() && strongDirection(previous) != strongDirection(next));
}

void peach_core_impl::cssStyleElement(CssHost& host, int slot, std::span<const uint8_t> bytes,
                                     CssElementBatch* batch) {
  auto& style = ensureDocument(host);
  auto& document = style.document;
  const auto node = styleNode(host, slot);
  auto& input = style.elementInput;
  if (!readElement<true>(bytes, input, batch)) return;
  if (input.flags & kClassReference) {
    const auto* name = batch ? batch->className(input.classId, input.flags & kResidentClass) : nullptr;
    if (!name) return;
    input.classes = *name;
  }
  if (input.tag == "#text") {
    style.textNodes.try_emplace(slot);
    cssStyleChildren(host, host.parent(slot));
    return;
  }
  bool derived = false;
  if (!document.element(node)) {
    if (input.tag.empty()) return;
    derived = true;
    document.adopt(node, input.tag, !input.svgReference);
    if (input.svgReference && *input.svgReference)
      style.vectors.adopt(slot, *input.svgReference, node, host.kind(slot) == PEACH_NODE_BOX);
    if (input.flags & kVirtual) style.virtualBody = slot;
    cssStyleChildren(host, host.parent(slot));
    cssStyleChildren(host, slot);
  }
  if (input.flags & kSvgPlacement) style.vectors.place(*input.svgReference, input.svgParent, input.svgOrder);
  bool vectorChanged = input.flags & kId;
  derived |= bool(input.flags & kId);
  if (input.flags & (kId | kClass)) {
    const auto* element = document.element(node);
    const auto identity = [&](const char* name) { return element->attribute(document.atoms().intern(name)); };
    document.identity(node, input.flags & kId ? input.id : identity("id"),
                      input.flags & kClass ? input.classes : identity("class"));
  }
  if (input.flags & kAttributes) {
    const auto* element = document.element(node);
    for (const auto& existing : element->attributes) {
      const auto name = document.atoms().text(existing.name);
      if (name == "id" || name == "class") continue;
      if (std::ranges::none_of(input.attributes, [name, element](const AttributeChange& change) {
        return element->html ? cssEqual(name, change.name) : name == change.name;
      })) input.attributes.push_back({name, {}, true});
    }
    const bool changed = std::ranges::any_of(input.attributes, [&](const AttributeChange& change) {
      return change.remove || !hasAttribute(document, *element, change.name) ||
          attribute(document, *element, change.name) != change.value;
    });
    if (changed) {
      const auto directionBefore = htmlDirection(document, *element);
      vectorChanged = true;
      derived = true;
      document.attributes(node, input.attributes);
      document.invalidate(node);
      const auto& updated = *document.element(node);
      if (updated.html && hasAttribute(document, updated, "inert")) style.inertNodes.insert(slot);
      else style.inertNodes.erase(slot);
      if (directionBefore != htmlDirection(document, updated))
        cssStyleChildren(host, host.parent(slot));
    }
  }
  if (input.flags & (kTag | kAttributes)) {
    const auto& element = *document.element(node);
    if (automaticDirection(document, element, htmlDirection(document, element)))
      style.automaticDirectionNodes.insert(slot);
    else style.automaticDirectionNodes.erase(slot);
  }
  if (input.flags & kInline) document.inlineStyle(node, input.declarations, input.retainedDeclarations);
  if (vectorChanged && input.svgReference)
    for (const auto* ancestor = document.element(node); ancestor && !ancestor->html;
         ancestor = document.elementAt(ancestor->parent))
      style.vectors.changed(ancestor->node.slot);
  bool motionListenChanged = false;
  if (input.flags & (kListen | kState)) {
    const auto found = style.domFacts.find(slot);
    CssStyle::DomFacts facts = found == style.domFacts.end() ? CssStyle::DomFacts{} : found->second;
    const auto before = facts;
    if (input.flags & kListen) facts.listen = input.listen;
    if (input.flags & kState) facts.hostFocus = input.hostFocus;
    if (facts.listen != before.listen || facts.hostFocus != before.hostFocus) {
      motionListenChanged = (((before.listen.capture | before.listen.bubble) ^
          (facts.listen.capture | facts.listen.bubble)) & (1u << PEACH_DOM_MOTION)) != 0;
      style.domFacts.insert_or_assign(slot, facts);
      derived = true;
    }
  }
  if (derived) deriveDomElement(host, style, slot);
  if (motionListenChanged && style.motionEvents.listenersChanged()) host.requestFrame();
}

namespace {
class CssDomElementFacts final : public DomElementFacts {
 public:
  CssDomElementFacts(const CssStyle& style, const Element& element)
      : document_(style.document), element_(element) {
    const auto& slots = style.domAttributeSlots;
    for (const auto& attr : element.attributes) {
      if (attr.key >= slots.size()) continue;
      const auto index = slots[attr.key];
      if (index == UINT8_MAX) continue;
      attributes_[index] = attr.text();
      present_ |= uint64_t{1} << index;
    }
  }
  bool withinAncestor(std::initializer_list<std::string_view> tags) const override {
    for (const auto* at = document_.elementAt(element_.parent); at && at->html;
         at = document_.elementAt(at->parent)) {
      const auto tag = document_.atoms().text(at->tag);
      for (const auto name : tags)
        if (tag == name) return true;
    }
    return false;
  }

 private:
  std::string_view attributeValue(DomAttribute name) const override {
    return attributes_[name.index];
  }
  const StyleDocument& document_;
  const Element& element_;
  std::array<std::string_view, std::size(kDomAttributeNames)> attributes_;
};

bool drawsOwnControl(const ComputedStyle* computed) {
  const auto* appearance = computed ? computed->entry(StyleGroup::Paint, PEACH_FIELD_appearance) : nullptr;
  return appearance && appearance->value[0] == PEACH_ENUM_appearance_none;
}

void deriveDomElement(CssHost& host, CssStyle& style, int slot) {
  const auto* element = style.document.element(styleNode(host, slot));
  if (!element || !element->html) return;
  // synthetic style records keep their native host's explicit semantics
  const auto tag = style.document.atoms().text(element->tag);
  if (tag.starts_with('#')) return;
  CssDomElementFacts facts(style, *element);
  facts.tag = tag;
  facts.capabilities = host.state.domCapabilities;
  facts.drawsOwnControl = drawsOwnControl(element->computed.get());
  facts.ownListen = host.domOwnListen(slot);
  facts.checked = element->state & peach::css::Checked;
  if (const auto found = style.domFacts.find(slot); found != style.domFacts.end()) {
    facts.listen = found->second.listen;
    facts.hostFocus = found->second.hostFocus;
  }
  host.domElementState(slot, domElementState(facts));
}
}  // namespace


void peach_core_impl::cssDomListenChanged(CssHost& host, int slot) {
  if (!host.style) return;
  deriveDomElement(host, *host.style, slot);
  if (host.style->motionEvents.listenersChanged()) host.requestFrame();
}

void peach_core_impl::cssStyleSheet(CssHost& host, std::span<const uint8_t> bytes,
                                    CssElementBatch* batch) {
  auto& style = ensureDocument(host);
  Input payload(bytes);
  const auto op = payload.word(), id = payload.word();
  const auto position = std::bit_cast<int32_t>(payload.word());
  const auto chunkIndex = payload.word();
  auto takeChunk = [&]() -> std::unique_ptr<SheetChunk> {
    if (batch && chunkIndex < batch->sheets.size()) return std::move(batch->sheets[chunkIndex]);
    return {};
  };
  bool changed = false;
  switch (op) {
    case PEACH_CSS_SHEET_ADD: changed = style.document.addSheet(id, position, takeChunk()); break;
    case PEACH_CSS_SHEET_ADD_COMPLETE:
      changed = style.document.addSheet(id, position, takeChunk(), CascadeOrigin::Author, true);
      break;
    case PEACH_CSS_SHEET_REPLACE:
      changed = style.document.moveSheet(id, position);
      changed |= style.document.replaceSheet(id, takeChunk());
      break;
    case PEACH_CSS_SHEET_REMOVE: changed = style.document.removeSheet(id); break;
    case PEACH_CSS_SHEET_ENABLE: changed = style.document.enableSheet(id, true); break;
    case PEACH_CSS_SHEET_DISABLE: changed = style.document.enableSheet(id, false); break;
    case PEACH_CSS_SHEET_APPEND:
      changed = style.document.moveSheet(id, position);
      changed |= style.document.appendSheet(id, takeChunk());
      break;
  }
  style.sheetsChanged |= changed;
}

bool peach_core_impl::cssStyleVector(CssHost& host, int slot, std::span<const uint8_t> bytes) {
  auto* style = host.style;
  double version = 0;
  if (bytes.size() >= sizeof(version)) std::memcpy(&version, bytes.data(), sizeof(version));
  const bool source = version == peach_vector::kSvgSource;
  if (!style) return source;
  const auto* element = style->document.elementAt(slot);
  if (!element || element->html || style->document.atoms().text(element->tag) != "svg") return source;
  if (source || bytes.empty()) style->vectors.set(slot, bytes);
  else style->vectors.clear(slot);
  return source || bytes.empty();
}

bool peach_core_impl::cssStyleVectorMotion(CssStyle* style, int slot, uint32_t channel, uint32_t unit,
                                           std::optional<double> value) {
  return style && style->vectors.setMotion(slot, channel, unit, value);
}

int peach_core_impl::cssStyleDocumentViewport(CssHost& host) {
  return host.style ? host.style->viewport.documentSlot() : -1;
}

std::vector<std::pair<int, std::string_view>> peach_core_impl::cssStyleViewTransitionNames(const CssStyle* style) {
  std::vector<std::pair<int, std::string_view>> names;
  if (!style) return names;
  for (const auto& [slot, name] : style->viewTransitionNames)
    names.emplace_back(slot, *name);
  return names;
}

// the platform can be the first to ask a container after layout
template<class Read>
static auto measuredPseudo(CssHost& host, const Read& read) {
  auto value = read();
  if (host.style->queries.needsMeasurement() && cssStyleMeasureContainers(host)) value = read();
  return value;
}

// the nearest element whose ::selection names a color gives it, from the element at `slot` up
static CssSelectionPaint declaredSelection(CssHost& host, int slot) {
  CssSelectionPaint paint;
  auto* style = host.style;
  if (!style || !style->document.hasPseudoRules(GeneratedPseudo::Selection)) return paint;
  std::vector<Node> ancestors;
  for (int at = slot; at >= 0; at = documentParent(host, *style, at)) {
    if (const auto* element = style->document.elementAt(at); element && element->computed)
      ancestors.push_back(element->node);
  }
  const auto rgba = [](const peach_style_entry& entry) {
    return std::array{float(entry.value[0]), float(entry.value[1]),
                      float(entry.value[2]), float(entry.value[3])};
  };
  StyleInputs inputs;
  inputs.dark = host.device().dark != 0;
  for (const Node origin : ancestors) {
    const auto highlight = measuredPseudo(host, [&] {
      return style->queries.computePseudo(origin, GeneratedPseudo::Selection,
          StyleHints{.tag = "#selection"}, style->values, inputs);
    });
    if (!highlight) continue;
    if (!paint.color && highlight->declaresColor)
      if (const auto* color = highlight->entry(StyleGroup::Inherited, PEACH_FIELD_color)) paint.color = rgba(*color);
    if (!paint.background)
      if (const auto* color = highlight->entry(StyleGroup::Paint, PEACH_FIELD_backgroundColor)) paint.background = rgba(*color);
    if (paint.color && paint.background) break;
  }
  return paint;
}

CssSelectionPaint peach_core_impl::cssStyleSelection(CssHost& host, int slot, bool withDefault) {
  if (!host.hasSelection(slot)) return {};
  auto paint = declaredSelection(host, host.parent(slot));
  if (withDefault && !paint.background && !paint.color) {
    paint.color = std::array{1.0f, 1.0f, 1.0f, 1.0f};
    paint.background = std::array{0.1f, 0.28f, 0.5f, 1.0f};
  }
  return paint;
}

CssSelectionPaint peach_core_impl::cssStyleFieldSelection(CssHost& host, int slot) {
  PlatformColorScope palette(host.state.platformColor, host.state.colorTraits);
  return declaredSelection(host, slot);
}

std::optional<Color> peach_core_impl::cssStyleFieldPlaceholder(CssHost& host, int slot) {
  if (!host.style || slot < 0 || !host.live(slot)) return {};
  const auto node = styleNode(host, slot);
  const auto* element = host.style->document.element(node);
  if (!element || !element->computed) return {};
  PlatformColorScope palette(host.state.platformColor, host.state.colorTraits);
  return measuredPseudo(host, [&] { return host.style->queries.placeholderColor(node, host.style->values); });
}

uint64_t peach_core_impl::cssStylePseudoRevision(const CssStyle* style) {
  return style ? style->queries.pseudoRevision() : 0;
}

bool peach_core_impl::cssStyleHasPlaceholderRules(const CssStyle* style) {
  return style && style->document.hasPseudoRules(GeneratedPseudo::Placeholder);
}

bool peach_core_impl::cssStyleWatchPlaceholder(CssStyle* style, int slot) {
  if (!style || slot < 0) return false;
  style->queries.watchPlaceholder(uint32_t(slot));
  return true;
}

std::optional<std::vector<int>> peach_core_impl::cssStyleTakeRestyledPlaceholders(CssStyle* style) {
  return style ? style->queries.takeRestyledPlaceholders() : std::nullopt;
}

void peach_core_impl::cssStylePositionBackground(CssHost& host) {
  if (host.style) host.style->viewport.positionBackground(host);
}

bool peach_core_impl::cssStyleFontMetricsChanged(CssHost& host) {
  auto* style = host.style;
  if (!style) return false;
  style->document.fontMetricsChanged();
  return !host.inTransaction() && cssStyleRestyle(host);
}

bool peach_core_impl::cssStyleHasWork(CssHost& host) {
  auto* style = host.style;
  if (!style) return false;
  style->queries.setEnvironment(cssQueryEnvironment(host));
  return style->restyledViewport != host.root() || style->sheetsChanged ||
      !style->changedParents.empty() || !style->retired.empty() || !style->textParents.empty() ||
      style->document.hasPendingRestyle() || style->queries.hasPendingChanges() ||
      style->vectors.hasPendingChanges() || style->animations.hasProgramChanges() ||
      style->animationRevision != style->queries.animationRevision() ||
      (!style->counterReaders.empty() && (style->countersMoved || style->counterTopology != host.topologyRevision()));
}

bool peach_core_impl::cssStyleRestyle(CssHost& host) {
  auto* style = host.style;
  if (!style) return false;
  if (!cssStyleHasWork(host)) {
    style->skipTransitions.clear();
    host.finishRestyle(false, false);
    if (style->transitions.active() || style->animations.active()) host.requestFrame();
    return false;
  }
  const int viewport = host.root();
  style->restyledViewport = viewport;
  PlatformColorScope palette(host.state.platformColor, host.state.colorTraits);
  adoptChangedChildren(host, *style);
  const bool generated = syncGenerated(host, *style, style->document.takeGeneratedDirty());
  adoptChangedChildren(host, *style);
  style->vectors.bindChildren(style->document);
  bool fontsChanged = false;
  if (style->sheetsChanged) {
    style->document.flushSheets();
    const auto chunks = style->document.activeChunks();
    style->queries.synchronizeSheets(chunks);
    std::vector<CssFontSource> fonts;
    const auto& atoms = style->document.atoms();
    for (const auto* chunk : chunks) {
      for (size_t i = 0; i < chunk->fonts.size(); ++i) {
        const auto& face = chunk->fonts[i];
        fonts.push_back({chunk->identity, i, atoms.text(face.family), face.source.in(*chunk->fontData),
                         chunk->fontData});
      }
    }
    fontsChanged = host.setFonts(fonts);
    if (fontsChanged) style->document.fontMetricsChanged();
    style->sheetsChanged = false;
    ++host.state.generation;
  }
  const auto root = styleNode(host, host.container());
  const QueryEnvironment env = cssQueryEnvironment(host);
  style->queries.setEnvironment(env);
  // a node, not an Element*: generated content can grow the document and move its elements
  Node html;
  if (viewport >= 0 && viewport == style->virtualBody) {
    for (int slot = host.firstChild(viewport); slot >= 0;
         slot = host.nextSibling(slot)) {
      const auto* element = style->document.elementAt(slot);
      if (!element || style->document.atoms().text(element->tag) != "html") continue;
      html = element->node;
      break;
    }
  }
  struct ApplyContext {
    CssHost& host;
    Node root;
    double now;
    StyleInputs inputs;
    bool explicitDocument, layout = false, transform = false, countersChanged = false;
    std::vector<Node> markers;
  } applied{host, root, host.now(), {}, bool(html), generated || fontsChanged};
  StyleRestyleContext context;
  context.root = html ? html : root;
  context.data = &applied;
  auto& inputs = applied.inputs;
  inputs.zeroAdvance = [&host](std::string_view family, double size, double weight, bool italic)
      -> std::optional<double> {
    const auto advance = host.fontMetric(family, size, weight, italic, CssFontMetric::ZeroAdvance);
    return advance && *advance > 0 ? advance : std::nullopt;
  };
  inputs.xHeight = [&host](std::string_view family, double size, double weight, bool italic) {
    return host.fontMetric(family, size, weight, italic, CssFontMetric::XHeight);
  };
  inputs.normalLineHeight = [&host](std::string_view family, double size, double weight, bool italic) {
    return host.fontMetric(family, size, weight, italic, CssFontMetric::LineHeight);
  };
  context.inputs = &inputs;
  context.hints = [](void* data, const Element& element, StyleHints& hints) {
    auto& host = static_cast<ApplyContext*>(data)->host;
    const auto& style = *host.style;
    const auto& document = style.document;
    const bool firstLetter = element.generated == GeneratedPseudo::FirstLetter;
    hints.svg = !element.html && !firstLetter;
    if (hints.svg && element.svgPresentation) hints.svgPresentation = element.svgPresentation->id;
    hints.generated = element.generated != GeneratedPseudo::None && !firstLetter;
    hints.marker = element.generated == GeneratedPseudo::Marker;
    hints.placeholder = element.generated == GeneratedPseudo::Placeholder;
    if (hints.placeholder)
      hints.placeholderMultiline = document.atoms().text(document.elementAt(element.parent)->tag) == "textarea";
    if (hints.svg && hints.tag == "svg") {
      hints.numericWidth = hints.numericHeight = true;
      if (const auto size = style.vectors.intrinsicSize(element.node.slot)) {
        hints.intrinsicWidth = size->first;
        hints.intrinsicHeight = size->second;
      }
    }
    if (element.generated == GeneratedPseudo::Before)
      hints.buttonLabel = document.buttonLabel(*document.elementAt(element.parent));
    // html draws an input button as a button
    if (document.isInputButton(element)) hints.tag = "button";
    if (hints.tag == "button" && (host.state.domCapabilities & (PEACH_DOM_UIKIT_BUTTON | PEACH_DOM_ANDROID_BUTTON)))
      hints.systemButton = PEACH_SYSTEM_BUTTON |
          (host.state.domCapabilities & PEACH_DOM_ANDROID_BUTTON ? PEACH_SYSTEM_BUTTON_MATERIAL : 0) | (element.state & Active ? PEACH_SYSTEM_BUTTON_PRESSED : 0) |
          (element.state & Disabled ? PEACH_SYSTEM_BUTTON_DISABLED : 0);
    if (hints.tag == "input") {
      constexpr std::string_view types[]{"checkbox", "radio", "range", "hidden", "password", "email", "tel",
        "url", "search", "number", "date", "time", "datetime-local", "color"};
      const auto authored = attribute(document, element, "type");
      const auto found = std::ranges::find_if(types, [authored](auto type) { return cssEqual(authored, type); });
      hints.inputType = found == std::end(types) ? "text" : *found;
      hints.androidCheckable = (host.state.domCapabilities & PEACH_DOM_ANDROID_CHECKABLES) &&
          (cssEqual(authored, "checkbox") || cssEqual(authored, "radio"));
      hints.uikitSwitch = (host.state.domCapabilities & PEACH_DOM_UIKIT_SWITCH) && cssEqual(authored, "checkbox");
    }
    hints.direction = style.automaticDirectionNodes.contains(element.node.slot)
        ? containedDirection(host, style, element.node.slot) : htmlDirection(document, element);
    std::string_view span;
    const auto& atoms = document.atoms();
    for (const auto& attr : element.attributes) {
      const auto name = atoms.text(element.html ? attr.key : attr.name);
      if (hints.svg) {
        if (const int bit = svgPresentationAttributeIndex(name); bit >= 0)
          hints.svgPresentationMask |= uint64_t(1) << bit;
      }
      if (name == "width") hints.width = attr.text();
      else if (name == "height") hints.height = attr.text();
      else if (name == "colspan") hints.columnSpan = attr.text();
      else if (name == "span") span = attr.text();
      else if (name == "rowspan") hints.rowSpan = attr.text();
      else if (name == "hidden") hints.hidden = true;
    }
    if (hints.columnSpan.empty()) hints.columnSpan = span;
    hints.link = element.state & Link;
  };
  context.attribute = [](void* data, Node node, ValueView name) -> SharedValue {
    const auto& document = static_cast<ApplyContext*>(data)->host.style->document;
    const auto* element = document.element(node);
    if (element && element->generated != GeneratedPseudo::None) element = document.elementAt(element->parent);
    if (!element) return {};
    const auto& atoms = document.atoms();
    const std::string_view key = name.front().text;
    for (const auto& attr : element->attributes) {
      if (atoms.text(element->html ? attr.key : attr.name) != key) continue;
      const auto value = attr.text();
      if (name.size() == 1)
        return std::make_shared<ValueTokens>(ValueTokens{{ValueTokenKind::String, std::string(value)}});
      const auto parsed = tokenizeValue(value);
      return parsed ? std::make_shared<ValueTokens>(std::move(*parsed)) : nullptr;
    }
    return {};
  };
  context.apply = [](void* data, Node node, const ComputedStyle* before, const ComputedStyle& after,
                     std::span<const peach_style_entry> entries, const ComputedStyle* starting,
                     bool ancestorHidden, bool ancestorWasHidden) {
    auto& context = *static_cast<ApplyContext*>(data);
    auto& host = context.host;
    ++host.state.generation;
    auto* style = host.style;
    const auto* element = style->document.element(node);
    const bool snapChanged = before ? before->scrollSnap != after.scrollSnap : after.scrollSnap.has_value();
    if (snapChanged) {
      if (after.scrollSnap)
        host.state.snapStyles[node.slot] = std::bit_cast<CssSnapStyle>(after.scrollSnap->offsets());
      else host.state.snapStyles.erase(node.slot);
      host.invalidateSnapAreas();
    }
    if (snapChanged || after.scrollPresentation != (before ? before->scrollPresentation : ScrollPresentation{}))
      host.layersChanged(node.slot);
    if (!element->html) {
      for (auto ancestor = element; ancestor && !ancestor->html; ancestor = style->document.elementAt(ancestor->parent))
        style->vectors.changed(ancestor->node.slot);
    }
    const bool vectorShape = !element->html && style->vectors.isShape(node.slot);
    bool transformAnimation = false;
    auto& firstStyled = style->firstStyled;
    if (!before && !starting) {
      if (size_t(node.slot) >= firstStyled.size()) firstStyled.resize(size_t(node.slot) * 2 + 64);
      firstStyled[node.slot] = host.state.seen;
    }
    const bool skipTransition =
        (before && size_t(node.slot) < firstStyled.size() && firstStyled[node.slot] == host.state.seen) ||
        (!style->skipTransitions.empty() && style->skipTransitions.contains(node.slot));
    const bool changes = !vectorShape && style->animations.transition(node, context.now,
        skipTransition ? nullptr : starting ? starting : before, after,
        ancestorHidden || ancestorWasHidden || displayOf(&after) == PEACH_ENUM_display_none ||
            (!starting && displayOf(before) == PEACH_ENUM_display_none),
        style->queries, style->values, context.inputs);
    const bool animates = changes || after.animations || (before && before->animations);
    const bool transitions = !skipTransition && (after.transitions || (before && before->transitions));
    // release the channels before a keyframe animation replaces a transition on the same layer.
    if (animates && !after.transitions && before && before->transitions)
      style->transitions.stopPresentation(host, node.slot);
    const auto animated = animates
        ? style->animations.update(host, node, context.now, element->computed, style->values,
                                   style->queries, context.inputs, transformAnimation, vectorShape)
        : Records{};
    style->filterPresentation.clear();
    uint8_t filtered = 0;
    bool transformMotion = false;
    const auto presentation = transitions
        ? style->transitions.update(host, node.slot, context.now, before, after, transformMotion, starting,
            ancestorHidden, ancestorWasHidden, vectorShape, animates ? style->animations.filters(node.slot) : 0,
            filtered, style->filterPresentation)
        : Records{};
    if (transformMotion && style->animations.animatesTransform(node.slot))
      style->transitions.stopPresentation(host, node.slot);
    if (animates || transitions) {
      style->motionScratch.clear();
      style->motions(node.slot, style->motionScratch);
      if (!style->motionScratch.empty() || style->motionEvents.watches(node.slot))
        style->motionEvents.restyled(node.slot);
    }
    if ((animates || transitions) && (style->transitions.moves(node.slot, PEACH_FIELD_color) ||
        style->animations.moves(node.slot, PEACH_FIELD_color)))
      style->movingColors.try_emplace(node.slot);
    if (vectorShape) {
      if (after.counters) style->counterSources.insert(node.slot);
      else if (!style->counterSources.empty()) style->counterSources.erase(node.slot);
      if (animates || transitions) {
        if (transformMotion || transformAnimation)
          applyTransformPresentation(host, node.slot, after, context.layout, context.transform);
        // a value that has stopped moving goes back to the style's own
        if (!style->animations.moves(node.slot, PEACH_FIELD_opacity) && !style->transitions.moves(node.slot, PEACH_FIELD_opacity))
          style->vectors.setAnimatedOpacity(node.slot, std::nullopt);
        else if (!animated.empty()) host.apply(node.slot, animated, context.layout, context.transform);
        if (!presentation.empty()) host.apply(node.slot, presentation, context.layout, context.transform);
      }
      return;
    }
    if (drawsOwnControl(before) != drawsOwnControl(&after)) deriveDomElement(host, *style, node.slot);
    const int beforeDisplay = displayOf(before), afterDisplay = displayOf(&after);
    const bool displayChanged = beforeDisplay != afterDisplay;
    const bool hasViewTransition = after.viewTransitionName && afterDisplay != PEACH_ENUM_display_none &&
        afterDisplay != PEACH_ENUM_display_contents;
    if (hasViewTransition) {
      if (!before || displayChanged || before->viewTransitionName != after.viewTransitionName)
        style->viewTransitionNames.insert_or_assign(node.slot, after.viewTransitionName);
    } else if (before && before->viewTransitionName) {
      style->viewTransitionNames.erase(node.slot);
    }
    const bool hadViewTransition = before && before->viewTransitionName &&
        beforeDisplay != PEACH_ENUM_display_none && beforeDisplay != PEACH_ENUM_display_contents;
    if (hasViewTransition != hadViewTransition)
      host.setZeroStacking(node.slot, hasViewTransition, static_cast<uint8_t>(peach_paint::ZeroStacking::ViewTransition));
    if ((beforeDisplay == PEACH_ENUM_display_list_item) != (afterDisplay == PEACH_ENUM_display_list_item))
      context.markers.push_back(node);
    if (!before || displayChanged || before->inheritedGroupPtr() != after.inheritedGroupPtr())
      markTextParents(*style, *element, displayChanged);
    if (after.counters || afterDisplay == PEACH_ENUM_display_list_item) style->counterSources.insert(node.slot);
    else if (!style->counterSources.empty()) style->counterSources.erase(node.slot);
    if (!style->counterReaders.empty())
      context.countersChanged |= displayChanged || (before ? before->counters != after.counters : bool(after.counters));
    if (element->generated != GeneratedPseudo::None && element->generated != GeneratedPseudo::Placeholder &&
        element->generated != GeneratedPseudo::FirstLetter) {
      if (element->generated == GeneratedPseudo::Marker) {
        const auto* position = after.entry(StyleGroup::Inherited, PEACH_FIELD_listStylePosition);
        context.layout |= host.setOutsideMarker(node.slot,
            !position || position->value[0] == PEACH_ENUM_listStylePosition_outside);
      }
      const auto& content = after.generatedContent;
      if (content && !content->counted.empty()) {
        style->counterReaders.insert(node.slot);
        context.countersChanged = true;
      } else {
        context.countersChanged |= style->counterReaders.erase(node.slot) != 0;
        context.layout |= setGeneratedText(host, *style, node.slot, content ? content->text : std::string_view{});
      }
    }
    if (node == context.root)
      host.setPageColorScheme(after.text().nativeDark, after.text().followsColorSchemePreference());
    if (node == context.root || (context.explicitDocument && node.slot == style->virtualBody)) return;
    const auto tag = style->document.atoms().text(element->tag);
    if (before && element->html && (tag == "input" || tag == "textarea" || tag == "progress")) {
      // the platform takes these fields when the control is configured
      for (auto rest = entries; !rest.empty(); rest = rest.subspan(peach_style_store::styleSpan(rest.data(), rest.size()))) {
        const auto field = rest.front().field;
        if (field == PEACH_FIELD_tintColor || (tag == "input" && field == PEACH_FIELD_appearance) ||
            (tag == "textarea" && field == PEACH_FIELD_lineHeight)) {
          host.controlStyleChanged(node.slot);
          break;
        }
      }
    }
    if (element->html && (tag == "fieldset" || tag == "legend"))
      host.setFieldsetPart(node.slot, tag == "legend");
    if (element->html && (tag == "button" || tag == "input"))
      context.layout |= host.setCentersContent(node.slot, tag == "button" || style->document.isInputButton(*element));
    if (element->html && tag == "select") context.layout |= host.setUnseenContent(node.slot, true);
    const auto& text = after.text();
    if (text.nativeDark || (before && before->text().nativeDark))
      host.setNativeColorScheme(node.slot, text.nativeDark, text.followsColorSchemePreference());
    if (after.controlIntrinsicSize != (before ? before->controlIntrinsicSize : std::nullopt)) {
      const auto size = after.controlIntrinsicSize.value_or(std::array<float, 2>{NAN, NAN});
      host.setControlIntrinsicSize(node.slot, size[0], size[1]);
      context.layout = true;
    }
    if (after.inlineStaticPosition != (before && before->inlineStaticPosition))
      context.layout |= host.setInlineStaticPosition(node.slot, after.inlineStaticPosition);
    if ((before && before->anchor) || after.anchor) {
      const auto* property = after.entry(StyleGroup::Box, PEACH_FIELD_position);
      const auto position = property ? property->value[0] : PEACH_ENUM_position_static;
      const bool outOfFlow = position == PEACH_ENUM_position_absolute || position == PEACH_ENUM_position_fixed;
      if (after.anchor && (after.anchor->sizesBox() || (outOfFlow && after.anchor->placesInsets()))) {
        const auto [tracked, added] = style->anchors.try_emplace(node.slot);
        const auto* previous = before ? before->entry(StyleGroup::Box, PEACH_FIELD_position) : nullptr;
        if (added || !previous || previous->value[0] != position || !before->anchor ||
            *before->anchor != *after.anchor) {
          if (tracked->second) tracked->second->flip = 0;
          context.layout = true;
        }
      } else if (style->anchors.erase(node.slot)) {
        host.layoutChanged(node.slot);
        context.layout = true;
      } else if ((!before && !after.anchor->names.empty()) ||
                 (before && before->anchor != after.anchor)) {
        context.layout |= !style->anchors.empty();
      }
    }
    if (after.clipPath || (before && before->clipPath)) style->vectors.setClip(node.slot, after);
    if (before ? before->hitSlop != after.hitSlop :
        after.hitSlop != std::array<double, 4>{})
      host.hitSlopChanged(node.slot, after.hitSlop);
    const auto collapsed = [](const ComputedStyle* css) {
      const auto* value = css ? css->entry(StyleGroup::Inherited, PEACH_FIELD_visibility) : nullptr;
      return value && value->value[0] == PEACH_ENUM_visibility_collapse;
    };
    if (collapsed(before) != collapsed(&after)) {
      const auto display = displayOf(&after);
      if (display >= PEACH_ENUM_display_table_row_group && display <= PEACH_ENUM_display_table_row) {
        host.layoutChanged(node.slot);
        context.layout = true;
      }
    }
    if (after.cssContainingBlock != (before && before->cssContainingBlock))
      context.layout |= host.setStyleContainingBlock(node.slot, after.cssContainingBlock);
    if (after.willChangeOpacity != (before && before->willChangeOpacity))
      host.setZeroStacking(node.slot, after.willChangeOpacity,
                          static_cast<uint8_t>(peach_paint::ZeroStacking::WillChangeOpacity));
    if (filtered && !entries.empty()) {
      auto& model = style->filteredModel;
      model.clear();
      for (size_t offset = 0; offset < entries.size();) {
        const size_t span = peach_style_store::styleSpan(entries.data() + offset, entries.size() - offset);
        const auto field = entries[offset].field;
        if (!((filtered & 1) && field == PEACH_FIELD_filter) &&
            !((filtered & 2) && field == PEACH_FIELD_backdropFilter))
          model.insert(model.end(), entries.begin() + offset, entries.begin() + offset + span);
        offset += span;
      }
      entries = model;
    }
    if (!entries.empty()) {
      host.apply(node.slot, entries, context.layout, context.transform,
                 !before && !filtered ? element->computed : nullptr);
    }
    if ((!before && after.overflowClip != peach_scene::OverflowClipStyle{}) || (before &&
        (before->overflowClip != after.overflowClip ||
         (after.overflowClip != peach_scene::OverflowClipStyle{} &&
          before->groups[size_t(StyleGroup::Box)] != after.groups[size_t(StyleGroup::Box)])))) {
      auto clip = after.overflowClip;
      const auto* overflow = after.entry(StyleGroup::Box, PEACH_FIELD_overflow);
      if (overflow && overflow->value[0] != PEACH_ENUM_overflow_visible &&
          overflow->value[0] != PEACH_ENUM_overflow_clip) {
        clip.margin = 0;
        clip.box = peach_scene::OverflowClipBox::Padding;
      }
      host.overflowClipChanged(node.slot, clip);
      context.layout = true;
    }
    if (before && (before->fieldSizingContent || after.fieldSizingContent) &&
        host.hasTextField(node.slot) &&
        (before->fieldSizingContent != after.fieldSizingContent ||
         std::ranges::any_of(entries, [](const auto& entry) {
           return entry.field == PEACH_FIELD_fontSize || entry.field == PEACH_FIELD_lineHeight;
         }))) {
      host.textFieldMetricsChanged(node.slot);
      context.layout = true;
    }
    if (!style->filterPresentation.empty()) {
      host.apply(node.slot, style->filterPresentation,
                        context.layout, context.transform);
    }
    if (!animated.empty()) {
      host.apply(node.slot, animated,
                        context.layout, context.transform);
    }
    if (transformMotion || transformAnimation)
      applyTransformPresentation(host, node.slot, after, context.layout, context.transform);
    if (!presentation.empty()) {
      host.apply(node.slot, presentation,
                        context.layout, context.transform);
    }
  };
  style->queries.restyle(style->values, context);
  if (syncGenerated(host, *style, applied.markers, true)) {
    adoptChangedChildren(host, *style);
    applied.markers.clear();
    applied.layout = true;
    style->queries.restyle(style->values, context);
  }
  if (peach_block::kInlineLayout && syncFirstLetters(host, *style, inputs)) {
    adoptChangedChildren(host, *style);
    applied.layout = true;
    style->queries.restyle(style->values, context);
  }
  if (!style->counterReaders.empty() && (applied.countersChanged || style->countersMoved || style->counterTopology != host.topologyRevision()))
    applied.layout |= syncCounters(host, *style);
  const auto revision = style->queries.animationRevision();
  style->animations.collectChanged(style->animationRevision == revision ? std::nullopt : std::optional{revision},
                                   style->animationChanges);
  style->animationRevision = revision;
  if (!style->animationChanges.empty()) {
    for (const int slot : style->animationChanges) {
      const auto* element = style->document.elementAt(slot);
      if (!element || !element->computed) continue;
      bool transformAnimation = false;
      const auto entries = style->animations.update(host, element->node, applied.now, element->computed,
                                                     style->values, style->queries, inputs, transformAnimation,
                                                     style->vectors.isShape(slot));
      if (transformAnimation) {
        if (element->computed->transitions) style->transitions.stopPresentation(host, slot);
        applyTransformPresentation(host, slot, *element->computed, applied.layout, applied.transform);
      }
      if (entries.empty()) continue;
      host.apply(slot, entries,
                        applied.layout, applied.transform);
    }
  }
  style->viewport.update(host, style->document, viewport, style->document.element(html),
                         applied.layout, applied.transform);
  style->vectors.apply(host, style->document, applied.layout, applied.transform);
  inputs.query = env;
  inputs.dark = env.dark;
  std::unordered_map<std::shared_ptr<const ComputedStyle>, Records> initialTextStyles;
  Records textChanges;
  std::unordered_map<const ComputedStyle*, std::array<std::shared_ptr<const ComputedStyle>, 4>> inheritedText;
  for (const int parent : style->textParents) {
    const auto* element = style->document.elementAt(parent);
    if (!element || !element->computed) continue;
    const auto& parentStyle = element->computed;
    int display = displayOf(parentStyle.get());
    for (auto ancestor = style->document.elementAt(element->parent);
         ancestor && display == PEACH_ENUM_display_contents;
         ancestor = style->document.elementAt(ancestor->parent))
      display = displayOf(ancestor->computed.get());
    const bool flex = display == PEACH_ENUM_display_flex || display == PEACH_ENUM_display_inline_flex;
    StyleHints hints;
    hints.tag = "#text";
    auto& recipes = inheritedText[parentStyle.get()];
    int previous = -1;
    for (int child = style->nextText(parent); child >= 0; child = style->nextText(child)) {
      auto& current = style->textNodes.at(child);
      const auto& text = host.text(child);
      // css wraps neighboring text in one flex item, so only a run that is blank throughout goes
      if (flex && (previous < 0 || host.nextSibling(previous) != child)) {
        int word = child;
        while (word >= 0 && onlyCollapsibleWhitespace(host.text(word))) {
          const int next = host.nextSibling(word);
          word = next == style->nextText(word) ? next : -1;
        }
        hints.collapseWhitespace = word < 0;
      }
      previous = child;
      hints.hidden = element->generated != GeneratedPseudo::None && text.empty();
      auto& recipe = recipes[size_t(hints.collapseWhitespace) | size_t(hints.hidden) << 1];
      if (!recipe) recipe = style->values.compute({}, hints, parentStyle, inputs);
      auto next = recipe;
      if (next == current) continue;
      const auto initial = current ? nullptr : next;
      std::span<const peach_style_entry> entries;
      if (initial) {
        const auto [record, inserted] = initialTextStyles.try_emplace(initial);
        if (inserted) appendStyleChanges(nullptr, *initial, record->second);
        entries = record->second;
      } else {
        textChanges.clear();
        appendStyleChanges(current.get(), *next, textChanges);
        entries = textChanges;
      }
      current = std::move(next);
      if (!entries.empty()) {
        host.apply(child, entries, applied.layout, applied.transform, initial);
      }
    }
  }
  style->textParents.clear();
  if (!style->movingColors.empty()) {
    passMovingColors(host, *style, applied.now, true, applied.layout, applied.transform);
    if (style->vectors.hasPendingChanges())
      style->vectors.apply(host, style->document, applied.layout, applied.transform);
  }
  style->skipTransitions.clear();
  host.finishRestyle(applied.layout, applied.transform);
  if (cssStyleAnimating(style))
    host.requestFrame();
  return applied.layout || applied.transform;
}

void peach_core_impl::cssStyleScrollChanged(CssHost& host) {
  if (host.style && host.style->animations.scrollDriven())
    host.requestFrame();
}

const char* peach_core_impl::cssStyleEnding(const CssStyle* style, double time) {
  if (!style) return nullptr;
  if (style->transitions.active()) return "a transition";
  return style->animations.ending(time) ? "an animation" : nullptr;
}

bool peach_core_impl::cssStyleAnimating(const CssStyle* style) {
  return style && (style->transitions.active() || style->animations.active() || style->motionEvents.waiting());
}

bool peach_core_impl::cssStyleFrame(CssHost& host, double time) {
  auto* style = host.style;
  if (!style) return false;
  PlatformColorScope palette(host.state.platformColor, host.state.colorTraits);
  style->transformChanges.clear();
  const bool animationLayout = style->animations.advance(host, time, style->transformChanges);
  bool layout = style->transitions.advance(host, time, style->transformChanges);
  bool transform = false;
  passMovingColors(host, *style, time, false, layout, transform);
  std::sort(style->transformChanges.begin(), style->transformChanges.end());
  const auto slots = std::ranges::unique(style->transformChanges);
  for (int slot : std::ranges::subrange(style->transformChanges.begin(), slots.begin())) {
    const auto* element = style->document.elementAt(slot);
    if (element && element->computed) applyTransformPresentation(host, slot, *element->computed, layout, transform);
  }
  if (style->vectors.hasPendingChanges()) style->vectors.apply(host, style->document, layout, transform);
  style->motionEvents.frame(host, time, [&](int slot, std::vector<CssMotion>& out) { style->motions(slot, out); });
  if (style->motionEvents.waiting()) host.requestFrame();
  return animationLayout || layout;
}

const double* peach_core_impl::cssStyleHitSlop(CssHost& host, int slot) {
  if (!host.style) return nullptr;
  const auto* element = host.style->document.elementAt(slot);
  if (!element || !element->computed) return nullptr;
  const auto& slop = element->computed->hitSlop;
  return std::ranges::any_of(slop, [](double edge) { return edge > 0; }) ? slop.data() : nullptr;
}

std::span<const peach_style_entry> peach_core_impl::cssStyleComputedEntry(CssHost& host, int slot,
                                                                         uint32_t field) {
  if (!host.style) return {};
  const ComputedStyle* computed = nullptr;
  if (const auto* element = host.style->document.elementAt(slot)) computed = element->computed.get();
  else if (const auto text = host.style->textNodes.find(slot); text != host.style->textNodes.end())
    computed = text->second.get();
  if (!computed) return {};
  for (const auto& group : computed->groups) {
    if (!group) continue;
    const auto& records = group->entries;
    for (size_t at = 0; at < records.size();) {
      const size_t span = peach_style_store::styleSpan<false>(&records[at], records.size() - at);
      if (!span || records[at].field > field) break;
      if (records[at].field == field) return {&records[at], span};
      at += span;
    }
  }
  return {};
}

bool peach_core_impl::cssStyleMeasureContainers(CssHost& host) {
  auto* style = host.style;
  if (!style) return false;
  bool changed = false;
  style->queries.sizeReaders(style->sizeReaders);
  for (const auto& reader : style->sizeReaders) {
    const Node node{queryElementSlot(reader), uint32_t(reader >> 32)};
    if (!style->document.element(node)) continue;
    double size[2];
    const auto box = host.containedContentSize(node.slot, size)
        ? std::optional{QuerySize{size[0], size[1]}} : std::nullopt;
    changed |= style->queries.contentBox(node, box);
  }
  return changed;
}

namespace {
using namespace peach_core_style;
constexpr LayoutKey anchorEdges[]{k_top, k_right, k_bottom, k_left};
constexpr LayoutKey anchorSizes[]{k_width, k_height, k_minWidth, k_minHeight, k_maxWidth, k_maxHeight};
static_assert(std::size(anchorSizes) == kAnchorSizes.size());
constexpr LayoutKey anchorMargins[]{k_marginTop, k_marginRight, k_marginBottom, k_marginLeft};
constexpr unsigned axisStart[]{3, 0}, axisEnd[]{1, 2};

std::optional<double> anchorLength(const Authored& style, LayoutKey key, double basis) {
  if (style.unit[key] == kUnitPoint + 1) return style.value[key];
  if (style.unit[key] == kUnitPercent + 1) return style.value[key] * basis * 0.01;
  return {};
}

std::array<double, 2> anchorOrigin(CssHost& host, int slot) {
  std::array<double, 2> origin{};
  for (; slot >= 0; slot = host.parent(slot)) {
    const auto* frame = host.doubles(slot);
    origin[0] += frame[peach_scene::kX];
    origin[1] += frame[peach_scene::kY];
  }
  return origin;
}
}  // namespace

bool peach_core_impl::cssStyleAnchorLayout(CssHost& host, int slot, Authored& layout) {
  const auto& positions = host.style->anchors;
  const auto found = positions.find(slot);
  if (found == positions.end() || !found->second) return false;
  layout = host.authoredLayout(slot);
  for (size_t size = 0; size < std::size(anchorSizes); ++size) {
    if (const auto value = found->second->sizes[size]) set(layout, anchorSizes[size], kUnitPoint, *value);
  }
  if (!found->second->placesInsets) return true;
  for (int edge = 0; edge < 4; ++edge) {
    const auto value = found->second->insets[edge];
    set(layout, anchorEdges[edge], value ? kUnitPoint : kUnitUnset, value.value_or(0));
  }
  for (int axis = 0; axis < 2; ++axis) {
    if (!(found->second->flip & (axis == 0 ? FlipInline : FlipBlock))) continue;
    const auto start = anchorMargins[axisStart[axis]], end = anchorMargins[axisEnd[axis]];
    std::swap(layout.value[start], layout.value[end]);
    std::swap(layout.unit[start], layout.unit[end]);
  }
  return true;
}

bool peach_core_impl::cssStyleHasAnchors(const CssStyle* style) {
  return style && !style->anchors.empty();
}

bool peach_core_impl::cssStyleMeasureAnchors(CssHost& host) {
  if (!cssStyleHasAnchors(host.style)) return false;
  using namespace peach_scene;
  auto& style = *host.style;
  bool anyVisible = false;
  for (const auto& [slot, _] : style.anchors) {
    bool visible = true;
    for (int cur = slot; cur >= 0; cur = host.parent(cur)) {
      const auto& layout = host.authoredLayout(cur);
      if (host.hiddenByParent(cur) ||
          (layout.unit[k_display] && layout.value[k_display] == PEACH_ENUM_display_none)) {
        visible = false;
        break;
      }
    }
    if (visible) {
      anyVisible = true;
      break;
    }
  }
  if (!anyVisible) return false;
  const int viewport = host.container();
  std::unordered_map<std::string_view, int> named;
  bool changed = false;
  const auto measure = [&](int slot, const AnchorStyle& placement, std::optional<CssStyle::AnchorPlacement>& previous) {
    const auto& layout = host.authoredLayout(slot);
    const auto position = layout.value[k_position];
    const bool outOfFlow = position == PEACH_ENUM_position_absolute || position == PEACH_ENUM_position_fixed;
    int parent = viewport;
    if (!outOfFlow) {
      for (int at = host.parent(slot); at >= 0 && at != viewport; at = host.parent(at)) {
        const auto& candidate = host.authoredLayout(at);
        if (candidate.value[k_display] == PEACH_ENUM_display_contents ||
            candidate.value[k_display] == PEACH_ENUM_display_inline) continue;
        parent = at;
        break;
      }
    } else if (position == PEACH_ENUM_position_fixed) {
      const int containing = host.fixedContainingBlock(slot);
      if (containing >= 0) parent = containing;
    } else {
      for (int at = host.parent(slot); at >= 0 && at != viewport;
           at = host.parent(at)) {
        const auto& candidate = host.authoredLayout(at);
        if (candidate.value[k_display] == PEACH_ENUM_display_contents) continue;
        if ((candidate.unit[k_position] && candidate.value[k_position] != PEACH_ENUM_position_static) ||
            host.formsFixedContainingBlock(at)) {
          parent = at;
          break;
        }
      }
    }
    auto origin = anchorOrigin(host, parent);
    const auto* enclosing = host.doubles(parent);
    const auto* popup = host.doubles(slot);
    const auto* borders = enclosing + kBorderWidths;
    std::array<double, 2> size{enclosing[kWidth], enclosing[kHeight]};
    if (parent == viewport) size = {host.device().width, host.device().height};
    for (int axis = 0; axis < 2; ++axis) {
      origin[axis] += borders[axisStart[axis]];
      size[axis] -= borders[axisStart[axis]] + borders[axisEnd[axis]];
    }
    if (!outOfFlow && parent != viewport) {
      double content[4]{};
      host.contentInsets(parent, content, nullptr);
      for (int axis = 0; axis < 2; ++axis)
        size[axis] = enclosing[kWidth + axis] - content[axisStart[axis]] - content[axisEnd[axis]];
    }
    const auto findTarget = [&](std::string_view name) -> int {
      if (!outOfFlow) return -1;
      if (const auto found = named.find(name); found != named.end() && found->second != slot) return found->second;
      return -1;
    };
    const int areaTarget = placement.area ? findTarget(placement.target) : -1;
    const auto candidate = [&](uint8_t flips) {
      CssStyle::AnchorPlacement result{{}, parent, flips, outOfFlow && placement.placesInsets()};
      for (size_t property = 0; property < placement.sizes.size(); ++property) {
        const auto& expression = placement.sizes[property];
        if (!expression) continue;
        const double basis = size[property % 2];
        LengthContext lengths;
        lengths.anchorSize = [&](size_t index) -> std::optional<double> {
          if (index >= expression->references.size()) return {};
          const auto& reference = expression->references[index];
          const int target = findTarget(reference.name.empty() ? placement.target : reference.name);
          if (target >= 0) return host.doubles(target)[kWidth + reference.axis];
          if (reference.fallback) return reference.fallback->points + reference.fallback->percent * .01 * basis;
          return {};
        };
        uint32_t dependencies = 0;
        if (const auto used = evaluateMath(expression->math, lengths, dependencies, basis))
          result.sizes[property] = std::max(0.0, used->value);
      }
      if (!result.placesInsets) return std::pair{result, true};
      bool fits = true;
      for (int axis = 0; axis < 2; ++axis) {
        const unsigned lo = axisStart[axis], hi = axisEnd[axis];
        const bool flip = flips & (axis == 0 ? FlipInline : FlipBlock);
        for (const auto edge : {lo, hi}) {
          const bool trailing = edge == hi;
          const unsigned from = flip ? (trailing ? lo : hi) : edge;
          if (const auto& reference = placement.insets[from]) {
            const int target = findTarget(reference->name.empty() ? placement.target : reference->name);
            if (target >= 0) {
              const auto* frame = host.doubles(target);
              const double fraction = flip ? 1 - reference->fraction : reference->fraction;
              const double at = anchorOrigin(host, target)[axis] - origin[axis] +
                  fraction * frame[kWidth + axis];
              const auto& offset = reference->offset;
              result.insets[edge] = reference->multiplier * (trailing ? size[axis] - at : at) +
                  offset.points + offset.percent * .01 * size[axis];
            } else if (reference->fallback) {
              const auto& fallback = *reference->fallback;
              result.insets[edge] = fallback.points + fallback.percent * 0.01 * size[axis];
            }
          } else result.insets[edge] = anchorLength(layout, anchorEdges[from], size[axis]);
        }
        const double marginStart = anchorLength(layout, anchorMargins[flip ? hi : lo], size[0]).value_or(0);
        const double marginEnd = anchorLength(layout, anchorMargins[flip ? lo : hi], size[0]).value_or(0);
        const double extent = popup[kWidth + axis] + marginStart + marginEnd;
        auto& leading = result.insets[lo];
        auto& trailing = result.insets[hi];
        if (areaTarget >= 0 && !leading && !trailing) {
          uint8_t tracks = (*placement.area)[axis];
          if (flip) tracks = (tracks & AreaCenter) | ((tracks & AreaStart) << 2) | ((tracks & AreaEnd) >> 2);
          const double start = anchorOrigin(host, areaTarget)[axis] - origin[axis];
          const double end = start + host.doubles(areaTarget)[kWidth + axis];
          if (tracks == AreaEnd) leading = end;
          else if (tracks == AreaStart) trailing = size[axis] - start;
          else if (tracks == (AreaCenter | AreaEnd)) leading = start;
          else if (tracks == (AreaCenter | AreaStart)) trailing = size[axis] - end;
          else {
            const double centered = (start + end - extent) * 0.5;
            leading = tracks == AreaAll ? std::clamp(centered, 0.0, std::max(0.0, size[axis] - extent)) : centered;
          }
        }
        if (leading || trailing) {
          const double start = leading.value_or(size[axis] - trailing.value_or(0) - extent);
          fits &= start >= 0 && start + extent <= size[axis];
        }
      }
      return std::pair{result, fits};
    };
    auto [resolved, fits] = candidate(previous && previous->parent == parent ? previous->flip : 0);
    if (!fits && resolved.flip) {
      auto [base, baseFits] = candidate(0);
      if (baseFits) {
        resolved = std::move(base);
        fits = true;
      }
    }
    if (!fits) for (const auto flip : placement.flips) {
      if (flip == resolved.flip) continue;
      auto [fallback, fitsBounds] = candidate(flip);
      if (!fitsBounds) continue;
      resolved = std::move(fallback);
      break;
    }
    if (previous == resolved) return;
    previous = std::move(resolved);
    host.layoutChanged(slot);
    changed = true;
  };
  const auto visit = [&](auto&& self, int slot) -> void {
    const auto& layout = host.authoredLayout(slot);
    if (host.hiddenByParent(slot) ||
        (layout.unit[k_display] && layout.value[k_display] == PEACH_ENUM_display_none)) return;
    if (const auto* element = style.document.elementAt(slot); element && element->computed &&
        element->computed->anchor && !(host.integers(slot)[kFlags] & kDisplayContents)) {
      const auto& anchor = *element->computed->anchor;
      if (auto popup = style.anchors.find(slot); popup != style.anchors.end())
        measure(slot, anchor, popup->second);
      for (const auto& name : anchor.names) named.insert_or_assign(name, slot);
    }
    for (int child = host.firstChild(slot); child >= 0;
         child = host.nextSibling(child)) self(self, child);
  };
  visit(visit, viewport);
  return changed;
}

void peach_core_impl::cssStylePointer(CssHost& host, int slot, bool active) {
  if (auto* style = host.style) {
    while (slot >= 0 && !style->document.elementAt(slot))
      slot = host.parent(slot);
    const auto node = styleNode(host, slot);
    if (active) style->document.active(node);
    else style->document.hover(node);
  }
}

std::optional<bool> peach_core_impl::cssStylePointerNone(const CssStyle& style, int slot) {
  const auto* element = style.document.elementAt(slot);
  if (!element || !element->computed || element->computed->rn) return {};
  return element->computed->text().pointerNone;
}

// inert inherits, as chromium's computed style does: a positioned descendant
// hit tests from its stacking context, outside the inert element's walk
bool peach_core_impl::cssInert(CssHost& host, int slot) {
  const auto* style = host.style;
  if (!style || style->inertNodes.empty()) return false;
  for (; slot >= 0; slot = host.parent(slot))
    if (style->inertNodes.contains(slot)) return true;
  return false;
}

void peach_core_impl::CssInlineElementRecord::word(uint32_t value) {
  for (int shift = 0; shift < 32; shift += 8)
    bytes_.push_back(static_cast<uint8_t>(value >> shift));
}

void peach_core_impl::CssInlineElementRecord::string(std::string_view value) {
  word(static_cast<uint32_t>(value.size()));
  bytes_.insert(bytes_.end(), value.begin(), value.end());
}

void peach_core_impl::CssInlineElementRecord::begin(std::string_view tag, std::string_view classes,
    std::initializer_list<std::pair<std::string_view, std::string_view>> attributes) {
  bytes_.clear();
  word(kTag | kInline | (classes.empty() ? 0 : kClass) | (attributes.size() ? kAttributes : 0));
  string(tag);
  if (!classes.empty()) string(classes);
  if (attributes.size()) {
    word(static_cast<uint32_t>(attributes.size()));
    for (const auto& [name, value] : attributes) {
      string(name);
      string(value);
    }
  }
  countOffset_ = bytes_.size();
  word(0);
  count_ = 0;
}

void peach_core_impl::CssInlineElementRecord::number(std::string_view name, double value) {
  if (!std::isfinite(value)) return;
  string(name);
  word(1);
  const auto bits = std::bit_cast<uint64_t>(value);
  word(static_cast<uint32_t>(bits));
  word(static_cast<uint32_t>(bits >> 32));
  ++count_;
}

void peach_core_impl::CssInlineElementRecord::text(std::string_view name, std::string_view value) {
  string(name);
  word(0);
  string(value);
  ++count_;
}

void peach_core_impl::CssInlineElementRecord::append(const peach_service_value& declarations) {
  for (size_t index = 0; index < declarations.keys.size(); ++index) {
    const auto& name = declarations.keys[index];
    const auto& value = declarations.items[index];
    if (value.kind == PEACH_SERVICE_NUMBER) number(name, value.number);
    else if (value.kind == PEACH_SERVICE_TEXT) text(name, value.text);
  }
}

std::span<const uint8_t> peach_core_impl::CssInlineElementRecord::finish() {
  for (int byte = 0; byte < 4; ++byte)
    bytes_[countOffset_ + byte] = static_cast<uint8_t>(count_ >> (byte * 8));
  return bytes_;
}

peach_status peach_core_impl::cssValidateElement(CssElementBatch& batch, std::span<const uint8_t> bytes,
                                                CssClassDefinition& definition) {
  ElementInput input{};
  if (!readElement<false>(bytes, input, &batch)) return PEACH_E_SCHEMA;
  const bool defines = input.flags & kClassDefinition;
  const bool resident = input.flags & kResidentClass;
  if (resident && (!batch.resident || !input.classId || input.classId > kResidentCssClassLimit ||
                   (defines && input.classes->size() > 12288))) return PEACH_E_SCHEMA;
  if (input.classId) {
    const auto* known = batch.className(input.classId, resident);
    if (resident && defines && known) return *input.classes == *known ? PEACH_OK : PEACH_E_SCHEMA;
    if (bool(known) == defines) return PEACH_E_SCHEMA;
  }
  if (defines) definition = {input.classId, *input.classes, resident};
  return PEACH_OK;
}

std::string_view peach_core_impl::cssElementTag(std::span<const uint8_t> bytes) {
  Input input(bytes);
  ElementInput element{};
  return readElementIdentity(input, element) ? element.tag : std::string_view{};
}

peach_status peach_core_impl::cssStageSheet(CssHost& host, CssElementBatch& batch,
                                            peach_css_sheet_op op, uint32_t id, int32_t position,
                                            const uint8_t* bytes, size_t size,
                                            std::array<uint32_t, 4>& header) {
  if (!id || op < PEACH_CSS_SHEET_ADD || op > PEACH_CSS_SHEET_ADD_COMPLETE || (!bytes && size))
    return PEACH_E_INVALID;
  const bool loads = (op == PEACH_CSS_SHEET_ADD && size > 0) ||
      op == PEACH_CSS_SHEET_REPLACE || op == PEACH_CSS_SHEET_APPEND ||
      op == PEACH_CSS_SHEET_ADD_COMPLETE;
  uint32_t chunkIndex = UINT32_MAX;
  if (loads) {
    auto& style = ensureDocument(host);
    auto loaded = loadRuleSet({bytes, size}, style.document.atoms());
    if (!loaded) return PEACH_E_SCHEMA;
    chunkIndex = static_cast<uint32_t>(batch.sheets.size());
    batch.sheets.push_back(std::move(loaded));
  } else if (op != PEACH_CSS_SHEET_ADD && size) {
    return PEACH_E_INVALID;
  }
  header = {uint32_t(op), id, std::bit_cast<uint32_t>(position), chunkIndex};
  return PEACH_OK;
}

extern "C"
#ifdef __EMSCRIPTEN__
EMSCRIPTEN_KEEPALIVE
#endif
uint32_t peach_css_mask_supports(const char* property, size_t propertySize,
                                 const char* source, size_t sourceSize) {
  if (!property || !source || !propertySize || !sourceSize) return 0;
  const std::string_view name(property, propertySize);
  const auto tokens = tokenizeValue({source, sourceSize});
  if (!tokens) return 0;
  return supportsDeclaration(name, *tokens);
}

size_t peach_core_impl::cssQuerySelector(CssHost& host, int slot,
    peach_selector_query query, const uint8_t* bytes, size_t size, peach_node* out, size_t capacity) {
  if (!host.style || !bytes || !size || query > PEACH_SELECTOR_ALL) return 0;
  if (slot < 0 || !host.live(slot)) return 0;
  auto& document = host.style->document;
  const auto chunk = loadRuleSet({bytes, size}, document.atoms());
  if (!chunk) return 0;
  std::vector<Node> nodes;
  document.select(styleNode(host, slot), *chunk, static_cast<SelectorQuery>(query), nodes);
  if (out) for (size_t index = 0; index < std::min(capacity, nodes.size()); ++index)
    out[index] = host.handle(nodes[index].slot);
  return nodes.size();
}

uint32_t peach_core_impl::cssAnimate(CssHost& host, int slot,
    const uint8_t* bytes, size_t size, const char* easing, size_t easingSize,
    double duration, double delay, double iterations, uint32_t direction, uint32_t fill) {
  if (!host.style || !bytes || !easing || !std::isfinite(duration) || duration < 0 ||
      !std::isfinite(delay) || std::isnan(iterations) || iterations < 0 || direction > 3 || fill > 3)
    return 0;
  if (slot < 0 || !host.live(slot)) return 0;
  const auto tokens = tokenizeValue({easing, easingSize});
  const auto curve = tokens ? parseStyleTimingCurve(trimValue(*tokens)) : std::nullopt;
  if (!curve) return 0;
  auto& style = *host.style;
  auto chunk = loadRuleSet({bytes, size}, style.document.atoms());
  if (!chunk || chunk->keyframes.size() > 1 || !chunk->rules.empty()) return 0;
  StyleAnimation animation;
  animation.timing = {duration, delay, *curve};
  animation.iterations = std::isinf(iterations) ? -1 : iterations;
  animation.direction = direction;
  animation.fill = fill;
  const double now = host.now();
  const auto id = style.animations.start(host, slot, std::move(chunk), std::move(animation), now);
  host.refresh();
  return id;
}

uint32_t peach_core_impl::cssAnimation(CssHost& host, int slot, uint32_t id,
    peach_animation_command command, double value, double out[2]) {
  if (!host.style || !out || command > PEACH_ANIMATION_FINISH || !std::isfinite(value))
    return 0;
  if (slot < 0 || !host.live(slot)) return 0;
  auto& style = *host.style;
  const double now = host.now();
  const auto state = style.animations.command(host, slot, id, command, value, now, out, style.values);
  if (command != PEACH_ANIMATION_READ) host.refresh();
  return state;
}

size_t peach_core_impl::cssAnimationTimes(CssHost& host, int slot,
    double* values, size_t capacity) {
  if (!host.style) return 0;
  if (slot < 0 || !host.live(slot)) return 0;
  const auto& style = *host.style;
  const double now = host.now();
  std::vector<double> times;
  style.animations.times(slot, now, style.queries, times);
  style.transitions.times(slot, now, times);
  if (values && capacity >= times.size()) std::copy(times.begin(), times.end(), values);
  return times.size();
}

size_t peach_core_impl::cssComputedStyle(CssHost& host, int slot, uint8_t* bytes, size_t size) {
  if (!host.style) return 0;
  const auto node = styleNode(host, slot);
  const auto& style = *host.style;
  const auto* element = style.document.element(node);
  const auto text = style.textNodes.find(node.slot);
  const auto* computed = element ? element->computed.get() :
      text != style.textNodes.end() ? text->second.get() : nullptr;
  if (!computed) return 0;

  const double now = host.now();
  host.style->animations.samplePresented(node.slot, now);
  const auto sampled = sampledProperties(style, node.slot, now);
  const std::array paint{
      style.animations.sampledPaint(node.slot, PEACH_FIELD_experimental_backgroundPosition),
      style.animations.sampledPaint(node.slot, PEACH_FIELD_experimental_backgroundImage),
      style.animations.sampledPaint(node.slot, PEACH_FIELD_maskImage),
      style.animations.sampledPaint(node.slot, PEACH_FIELD_boxShadow),
  };
  const auto clip = style.animations.sampledClip(node.slot);
  const auto transforms = motionTransforms(style, node.slot);
  const bool hasTransform = std::ranges::any_of(transforms, [](const auto& group) { return group.has_value(); });
  const bool hasPaint = std::ranges::any_of(paint, [](auto entries) { return !entries.empty(); });
  if (hasTransform || clip || hasPaint || !sampled.empty()) {
    Records result;
    for (const auto& group : computed->groups) {
      const auto& entries = group->entries;
      for (size_t at = 0; at < entries.size();) {
        const auto field = entries[at].field;
        const auto count = peach_style_store::styleSpan(entries.data() + at, entries.size() - at);
        const bool paintOverride = hasPaint && std::ranges::any_of(paint, [field](auto entries) {
          return !entries.empty() && entries.front().field == field;
        });
        if (!(hasTransform && field == PEACH_FIELD_transform) && !(clip && field == PEACH_FIELD_clipPath) &&
            !paintOverride &&
            std::ranges::find(sampled, field, &peach_style_entry::field) == sampled.end())
          result.insert(result.end(), entries.begin() + at, entries.begin() + at + count);
        at += count;
      }
    }
    result.insert(result.end(), sampled.begin(), sampled.end());
    for (const auto entries : paint)
      result.insert(result.end(), entries.begin(), entries.end());
    if (hasTransform) appendTransformPresentation(*computed, transforms, result);
    if (clip) {
      const auto records = clip->empty() ? Records{{PEACH_FIELD_clipPath, PEACH_STYLE_UNSET, {}}}
                                         : textRecord(PEACH_FIELD_clipPath, *clip);
      result.insert(result.end(), records.begin(), records.end());
    }
    const auto required = result.size() * sizeof(peach_style_entry);
    if (required && bytes && size >= required) std::memcpy(bytes, result.data(), required);
    return required;
  }

  size_t required = 0;
  for (const auto& group : computed->groups)
    required += group->entries.size() * sizeof(peach_style_entry);
  if (bytes && size >= required) {
    for (const auto& group : computed->groups) {
      const size_t count = group->entries.size() * sizeof(peach_style_entry);
      if (count) std::memcpy(bytes, group->entries.data(), count);
      bytes += count;
    }
  }
  return required;
}

uint32_t peach_core_impl::cssTextStyle(CssHost& host, int slot,
    peach_css_text_style* output) {
  if (!host.style || !output) return 0;
  if (slot < 0 || !host.live(slot)) return 0;
  auto& css = *host.style;
  const auto node = styleNode(host, slot);
  const auto* element = css.document.element(node);
  if (!element || !element->computed) return 0;
  const auto& style = *element->computed;
  const auto* color = style.entry(StyleGroup::Inherited, PEACH_FIELD_color);
  const auto* size = style.entry(StyleGroup::Inherited, PEACH_FIELD_fontSize);
  output->font_size = size ? size->value[0] : style.text().fontSize;
  const auto* family = style.entry(StyleGroup::Inherited, PEACH_FIELD_fontFamily);
  const auto name = family ? peach_style_store::styleText(*family) : std::string_view{};
  output->font_family = name.data();
  output->font_family_size = name.size();
  const auto* weight = style.entry(StyleGroup::Inherited, PEACH_FIELD_fontWeight);
  const auto* spacing = style.entry(StyleGroup::Inherited, PEACH_FIELD_letterSpacing);
  const auto* slant = style.entry(StyleGroup::Inherited, PEACH_FIELD_fontStyle);
  output->font_weight = weight ? weight->value[0] : 400;
  output->letter_spacing = spacing ? spacing->value[0] : 0;
  output->italic = slant && slant->value[0] == PEACH_ENUM_fontStyle_italic;
  output->rtl = style.text().rtl;
  const auto* align = style.entry(StyleGroup::Inherited, PEACH_FIELD_textAlign);
  output->text_align = align ? uint32_t(align->value[0]) : PEACH_ENUM_textAlign_start;
  if (output->text_align == PEACH_ENUM_textAlign_start || output->text_align == PEACH_ENUM_textAlign_end)
    output->text_align = (output->text_align == PEACH_ENUM_textAlign_end) != style.text().rtl
        ? PEACH_ENUM_textAlign_right : PEACH_ENUM_textAlign_left;
  if (color) std::copy_n(color->value, 4, output->color);
  else {
    std::fill_n(output->color, 3, 0);
    output->color[3] = 1;
  }
  output->has_caret = style.text().caret.has_value();
  if (output->has_caret)
    std::copy(style.text().caret->begin(), style.text().caret->end(), output->caret);
  output->has_placeholder = 0;
  if ((host.kind(slot) == PEACH_NODE_LEAF || !host.generatesPlaceholder(slot, true)) &&
      !css.document.placeholder(node).empty()) {
    if (const auto color = cssStyleFieldPlaceholder(host, slot)) {
      std::copy(color->begin(), color->end(), output->placeholder);
      output->has_placeholder = 1;
    }
  }
  return 1;
}

void peach_core_impl::cssStyleInvalidate(CssHost& host, int slot) {
  if (!host.style || slot < 0 || !host.live(slot)) return;
  const auto node = styleNode(host, slot);
  if (host.style->document.element(node)) host.style->document.invalidate(node);
}

uint32_t peach_core_impl::cssClassTextStyle(CssHost& host, int slot, std::string_view tag,
    std::string_view classes, peach_css_class_text_style* output) {
  static_assert(sizeof(peach_css_class_text_style) == 320);
  if (!host.style || !output) return 0;
  *output = {};
  host.settleLayout();
  auto& style = *host.style;
  peach::css::Node parent{};
  for (int at = slot; at >= 0; at = host.parent(at)) {
    if (!host.live(at)) continue;
    const auto node = styleNode(host, at);
    const auto* element = style.document.element(node);
    if (element && element->computed) {
      parent = node;
      break;
    }
  }
  if (!parent) {
    const int viewport = cssStyleDocumentViewport(host);
    if (viewport >= 0) {
      const auto node = styleNode(host, viewport);
      const auto* element = style.document.element(node);
      if (element && element->computed) parent = node;
    }
  }
  if (!parent) return 0;
  PlatformColorScope palette(host.state.platformColor, host.state.colorTraits);
  const auto computed = style.queries.resolveVirtualChildStyle(parent, tag, classes, style.values);
  if (!computed) return 0;
  if (const auto* size = computed->entry(StyleGroup::Inherited, PEACH_FIELD_fontSize)) {
    output->font_size = size->value[0];
    output->has_font_size = 1;
  }
  if (const auto* weight = computed->entry(StyleGroup::Inherited, PEACH_FIELD_fontWeight)) {
    if (weight->unit == PEACH_STYLE_NUMBER) {
      output->font_weight = weight->value[0];
      output->has_font_weight = 1;
    } else if (weight->unit == PEACH_STYLE_TEXT) {
      const auto text = peach_style_store::styleText(*weight);
      if (text == "bold") {
        output->font_weight = 700;
        output->has_font_weight = 1;
      } else if (text == "normal") {
        output->font_weight = 400;
        output->has_font_weight = 1;
      } else if (!text.empty()) {
        char* end = nullptr;
        const double parsed = std::strtod(std::string(text).c_str(), &end);
        if (end && *end == '\0' && parsed > 0) {
          output->font_weight = parsed;
          output->has_font_weight = 1;
        }
      }
    }
  }
  if (const auto* color = computed->entry(StyleGroup::Inherited, PEACH_FIELD_color)) {
    std::copy_n(color->value, 4, output->color);
    output->has_color = 1;
  }
  if (const auto* family = computed->entry(StyleGroup::Inherited, PEACH_FIELD_fontFamily)) {
    const auto text = peach_style_store::styleText(*family);
    const size_t n = std::min(text.size(), sizeof(output->font_family) - 1);
    std::memcpy(output->font_family, text.data(), n);
    output->font_family[n] = '\0';
    output->font_family_size = static_cast<uint32_t>(n);
  }
  return 1;
}

uint32_t peach_core_impl::cssColor(CssHost& host, int slot,
    const char* source, size_t size, double rgba[4]) {
  if (!host.style || !source || !rgba) return 0;
  auto& style = *host.style;
  if (slot < 0 || !host.live(slot)) return 0;
  int ancestor = host.parent(slot);
  for (; ancestor >= 0; ancestor = host.parent(ancestor)) {
    const auto node = styleNode(host, ancestor);
    if (!style.document.element(node)) continue;
    const auto value = tokenizeValue({source, size});
    if (!value) return 0;
    PlatformColorScope palette(host.state.platformColor, host.state.colorTraits);
    const auto color = style.queries.resolveChildColor(node, *value);
    if (!color) return 0;
    std::copy(color->begin(), color->end(), rgba);
    return 1;
  }
  return 0;
}

void peach_core_impl::cssStyleFocus(CssHost& host, int slot, bool visible) {
  if (!host.style) return;
  host.style->document.focus(styleNode(host, slot), visible);
  host.refresh();
}

uint8_t peach_core_impl::cssStyleTouchAction(CssHost& host, int slot) {
  const auto* element = host.style ? host.style->document.element(styleNode(host, slot)) : nullptr;
  return element && element->computed ? element->computed->touchAction : peach::input::touch_action::kAuto;
}

peach_core_impl::CssFieldMetrics peach_core_impl::cssStyleFieldMetrics(CssHost& host, int slot) {
  const auto* element = host.style ? host.style->document.element(styleNode(host, slot)) : nullptr;
  if (!element || !element->computed) return {16, 19, false};
  const auto& style = *element->computed;
  const auto* size = style.entry(peach::css::StyleGroup::Inherited, PEACH_FIELD_fontSize);
  const auto* line = style.entry(peach::css::StyleGroup::Inherited, PEACH_FIELD_lineHeight);
  const double fontSize = size ? size->value[0] : style.text().fontSize;
  return {fontSize, line ? line->value[0] : std::round(fontSize * 1.2), style.fieldSizingContent};
}

int peach_core_impl::cssPointerTarget(CssHost& host, int slot) {
  if (!host.style) return -1;
  auto& document = host.style->document;
  for (; slot >= 0 && slot != host.root() && slot != host.container(); slot = host.parent(slot)) {
    const auto* element = document.element(styleNode(host, slot));
    if (!element || element->generated != GeneratedPseudo::None) continue;
    const auto tag = document.atoms().text(element->tag);
    if (!tag.empty() && tag.front() != '#') return slot;
  }
  return -1;
}

bool peach_core_impl::cssStyleDisabled(CssHost& host, int slot) {
  const auto* element = host.style ? host.style->document.element(styleNode(host, slot)) : nullptr;
  return element && (element->state & peach::css::Disabled);
}

uint64_t peach_core_impl::cssStyleDisabledRevision(CssHost& host) {
  return host.style ? host.style->document.disabledRevision() : 0;
}

void peach_core_impl::cssStyleTextValueEmpty(CssHost& host, int slot, std::optional<bool> empty) {
  if (host.style && host.style->document.textValueEmpty(styleNode(host, slot), empty))
    host.refresh();
}

std::string_view peach_core_impl::cssStyleAttribute(CssHost& host, int slot,
                                                   std::string_view name) {
  const auto* element = host.style ? host.style->document.element(styleNode(host, slot)) : nullptr;
  return element ? attribute(host.style->document, *element, name) : std::string_view{};
}

std::optional<std::string_view> peach_core_impl::cssStyleLinkHref(CssHost& host, int slot) {
  const auto* element = host.style ? host.style->document.element(styleNode(host, slot)) : nullptr;
  if (!element || !(element->state & peach::css::AnyLink)) return std::nullopt;
  return attribute(host.style->document, *element, "href");
}

namespace {

// blink formats a computed number to six significant digits
std::string blinkNumber(double value) {
  char text[32];
  std::snprintf(text, sizeof text, "%.6g", value == 0 ? 0 : value);
  return text;
}

std::string computedTransform(CssHost& host, int slot, const ComputedStyle& computed) {
  auto& style = *host.style;
  style.animations.samplePresented(slot, host.now());
  const size_t group = kTransformProperties.size() - 1;
  auto records = style.transitions.transforms(slot, group);
  if (!records) records = style.animations.transforms(slot, group);
  const auto entries = records.value_or(transformEntries(computed.transforms[group]));
  if (entries.empty()) return "none";

  const auto* box = host.doubles(slot);
  const auto matrix = peach_transform::operationsMatrix(entries, box[peach_scene::kWidth],
                                                          box[peach_scene::kHeight]);
  const bool is2D = peach_transform::is2D(matrix);
  constexpr std::array affine{0, 1, 4, 5, 12, 13};
  std::string value = is2D ? "matrix(" : "matrix3d(";
  const size_t count = is2D ? affine.size() : matrix.size();
  for (size_t i = 0; i < count; ++i) {
    if (i) value += ", ";
    value += blinkNumber(matrix[is2D ? affine[i] : i]);
  }
  return value + ")";
}

std::string serializedColor(const peach_style_entry& entry) {
  std::string rgb;
  for (int channel = 0; channel < 3; ++channel)
    rgb += (channel ? ", " : "") + blinkNumber(std::round(std::clamp(entry.value[channel], 0.0, 1.0) * 255));
  // cssom's <alphavalue>: two decimals when they keep the 8-bit alpha, else three
  const double alpha = std::clamp(entry.value[3], 0.0, 1.0);
  if (alpha >= 1) return "rgb(" + rgb + ")";
  double rounded = std::round(alpha * 100) / 100;
  if (std::round(rounded * 255) != std::round(alpha * 255)) rounded = std::round(alpha * 1000) / 1000;
  return "rgba(" + rgb + ", " + blinkNumber(rounded) + ")";
}

// initial computed text for the CSS longhands in value_properties.inc that a
// ComputedStyle record leaves unset
std::optional<std::string_view> computedInitial(std::string_view name) {
  static const std::unordered_map<std::string_view, std::string_view> initial{
      {"align-content", "normal"}, {"align-items", "normal"}, {"align-self", "auto"},
      {"app-region", "none"}, {"appearance", "none"}, {"aspect-ratio", "auto"},
      {"backface-visibility", "visible"}, {"background-color", "rgba(0, 0, 0, 0)"},
      {"border-bottom-color", ""}, {"border-bottom-left-radius", "0px"}, {"border-bottom-right-radius", "0px"},
      {"border-bottom-width", "0px"}, {"border-collapse", "separate"}, {"border-color", ""},
      {"border-left-color", ""}, {"border-left-width", "0px"}, {"border-radius", "0px"},
      {"border-right-color", ""}, {"border-right-width", "0px"}, {"border-spacing", "0px"},
      {"border-style", "none"}, {"border-top-color", ""}, {"border-top-left-radius", "0px"},
      {"border-top-right-radius", "0px"}, {"border-top-width", "0px"}, {"border-width", "0px"},
      {"bottom", "auto"}, {"box-sizing", "content-box"}, {"caption-side", "top"}, {"clear", "none"},
      {"color", "rgb(0, 0, 0)"}, {"column-gap", "normal"}, {"container-type", "normal"},
      {"content-visibility", "visible"}, {"cursor", "auto"}, {"direction", "ltr"}, {"display", "inline"},
      {"flex-basis", "auto"}, {"flex-direction", "row"}, {"flex-grow", "0"},
      {"flex-shrink", "1"}, {"flex-wrap", "nowrap"}, {"float", "none"},
      {"font-family", ""}, {"font-size", ""}, {"font-style", "normal"},
      {"font-variation-settings", "normal"}, {"font-weight", "400"},
      {"grid-auto-columns", "auto"}, {"grid-auto-flow", "row"}, {"grid-auto-rows", "auto"},
      {"grid-column-end", "auto"}, {"grid-column-start", "auto"},
      {"grid-row-end", "auto"}, {"grid-row-start", "auto"},
      {"grid-template-areas", "none"}, {"grid-template-columns", "none"}, {"grid-template-rows", "none"},
      {"height", "auto"}, {"hyphens", "manual"}, {"image-rendering", "auto"},
      {"initial-letter", "normal"}, {"isolation", "auto"},
      {"justify-content", "normal"}, {"justify-items", "normal"}, {"justify-self", "auto"},
      {"left", "auto"}, {"letter-spacing", "normal"}, {"line-height", "normal"},
      {"list-style-position", "outside"}, {"list-style-type", "disc"},
      {"margin-bottom", "0px"}, {"margin-left", "0px"}, {"margin-right", "0px"}, {"margin-top", "0px"},
      {"max-height", "none"}, {"max-width", "none"}, {"min-height", "0px"}, {"min-width", "0px"},
      {"mix-blend-mode", "normal"}, {"object-fit", "fill"}, {"object-position", "50% 50%"},
      {"opacity", "1"}, {"order", "0"},
      {"outline-color", ""}, {"outline-offset", "0px"}, {"outline-style", "none"}, {"outline-width", "0px"},
      {"overflow", "visible"}, {"overflow-wrap", "normal"}, {"overflow-x", "visible"}, {"overflow-y", "visible"},
      {"padding-bottom", "0px"}, {"padding-left", "0px"}, {"padding-right", "0px"}, {"padding-top", "0px"},
      {"perspective", "none"}, {"perspective-origin", "50% 50%"},
      {"pointer-events", "auto"}, {"position", "static"}, {"right", "auto"}, {"row-gap", "normal"},
      {"shape-margin", "0px"}, {"table-layout", "auto"},
      {"text-align", "start"}, {"text-align-last", "auto"},
      {"text-decoration-color", ""}, {"text-decoration-line", "none"},
      {"text-decoration-style", "solid"}, {"text-decoration-thickness", "auto"},
      {"text-indent", "0px"}, {"text-overflow", "clip"}, {"text-size-adjust", "auto"},
      {"text-transform", "none"}, {"text-underline-offset", "auto"}, {"text-wrap-style", "auto"},
      {"top", "auto"}, {"transform-box", "view-box"}, {"transform-style", "flat"},
      {"user-select", "auto"}, {"vertical-align", "baseline"}, {"visibility", "visible"},
      {"-webkit-font-smoothing", "auto"}, {"-webkit-text-fill-color", ""},
      {"white-space", "normal"}, {"width", "auto"},
      {"word-break", "normal"}, {"word-spacing", "0px"}, {"z-index", "auto"},
  };
  const auto found = initial.find(name);
  if (found == initial.end()) return {};
  return found->second;
}

std::string formatLengthPair(double points, double percent) {
  if (percent != 0 && points != 0)
    return "calc(" + blinkNumber(percent) + "% + " + blinkNumber(points) + "px)";
  if (percent != 0) return blinkNumber(percent) + "%";
  return blinkNumber(points) + "px";
}

std::string computedValue(const ComputedStyle& computed, const Property& property,
                          std::string_view initial, const peach_style_entry* sample) {
  if (property.name == "font-size") {
    const auto* size = sample ? sample : computed.entry(StyleGroup::Inherited, PEACH_FIELD_fontSize);
    return blinkNumber(size ? size->value[0] : computed.text().fontSize) + "px";
  }
  if (property.name == "text-size-adjust") {
    using Adjustment = ComputedText::SizeAdjustment;
    const auto adjustment = computed.text().sizeAdjustment;
    if (adjustment.mode == Adjustment::Auto) return "auto";
    if (adjustment.mode == Adjustment::None) return "none";
    return blinkNumber(adjustment.factor * 100) + "%";
  }
  if (property.kind == PropertyKind::LineHeight) {
    if (sample && sample->unit != PEACH_STYLE_UNSET) return blinkNumber(sample->value[0]) + "px";
    if (const auto lineHeight = computed.text().lineHeight) return blinkNumber(*lineHeight) + "px";
    const auto* entry = computed.entry(property.group, property.field);
    if (entry && entry->unit != PEACH_STYLE_UNSET) return blinkNumber(entry->value[0]) + "px";
    return "normal";
  }
  const auto* entry = sample ? sample : computed.entry(property.group, property.field);
  if ((!entry || entry->unit == PEACH_STYLE_UNSET) && property.kind == PropertyKind::Radius &&
      property.field != PEACH_FIELD_borderRadius)
    entry = computed.entry(StyleGroup::Paint, PEACH_FIELD_borderRadius);
  if (!entry || entry->unit == PEACH_STYLE_UNSET) {
    // border/outline/text-decoration/-webkit-text-fill colors default to currentColor
    if (property.kind == PropertyKind::Color && initial.empty()) {
      const auto* color = computed.entry(StyleGroup::Inherited, PEACH_FIELD_color);
      return color && color->unit != PEACH_STYLE_UNSET ? serializedColor(*color) : "rgb(0, 0, 0)";
    }
    return std::string(initial);
  }
  switch (property.kind) {
    case PropertyKind::Keyword: {
      const auto ordinal = static_cast<size_t>(entry->value[0]);
      return ordinal < property.keywords.size() ? property.keywords[ordinal] : std::string(initial);
    }
    case PropertyKind::InitialLetter: {
      const auto size = blinkNumber(entry->value[0]);
      switch (int(entry->value[2])) {
        case 1: return size + " " + blinkNumber(entry->value[1]);
        case 2: return size + " drop";
        case 3: return size + " raise";
        default: return size;
      }
    }
    case PropertyKind::Color: return serializedColor(*entry);
    case PropertyKind::Text:
    case PropertyKind::Tracks:
    case PropertyKind::GridLine:
    case PropertyKind::VerticalAlign: return std::string(peach_style_store::styleText(*entry));
    case PropertyKind::StrokeWidth:
    case PropertyKind::PixelNumber: return blinkNumber(entry->value[0]) + "px";
    case PropertyKind::Length:
    case PropertyKind::Dimension:
    case PropertyKind::Minimum:
    case PropertyKind::Maximum:
    case PropertyKind::Inset:
    case PropertyKind::Gap:
    case PropertyKind::Thickness:
    case PropertyKind::UnderlineOffset:
    case PropertyKind::Perspective:
      if (entry->unit == PEACH_STYLE_AUTO) return "auto";
      if (entry->unit == PEACH_STYLE_TEXT) return std::string(peach_style_store::styleText(*entry));
      if (entry->unit == PEACH_STYLE_PERCENT) return blinkNumber(entry->value[0]) + "%";
      if (property.kind == PropertyKind::Thickness && entry->value[0] < 0) return "from-font";
      return blinkNumber(entry->value[0]) + "px";
    case PropertyKind::Radius: {
      if (entry->unit == PEACH_STYLE_NUMBER) return blinkNumber(entry->value[0]) + "px";
      const auto x = formatLengthPair(entry->value[0], entry->value[1] * 100);
      const auto y = formatLengthPair(entry->value[2], entry->value[3] * 100);
      return x == y ? x : x + " " + y;
    }
    case PropertyKind::Spacing:
      return entry->value[0] == entry->value[1]
          ? blinkNumber(entry->value[0]) + "px"
          : blinkNumber(entry->value[0]) + "px " + blinkNumber(entry->value[1]) + "px";
    case PropertyKind::Position:
      return formatLengthPair(entry->value[1], entry->value[0]) + " " +
          formatLengthPair(entry->value[3], entry->value[2]);
    case PropertyKind::Ratio:
      return blinkNumber(entry->value[0]) + " / 1";
    case PropertyKind::Number:
    case PropertyKind::Integer:
    case PropertyKind::Opacity:
    case PropertyKind::Weight:
    case PropertyKind::LineHeight:
      return blinkNumber(entry->value[0]);
  }
  return std::string(initial);
}

std::optional<std::string_view> computedBorderSideStyle(const ComputedStyle& computed, std::string_view property) {
  static constexpr std::string_view sides[]{"border-top-style", "border-right-style",
                                            "border-bottom-style", "border-left-style"};
  static constexpr std::string_view names[]{"none", "hidden", "solid", "dashed", "dotted",
                                            "double", "groove", "ridge", "inset", "outset"};
  for (size_t side = 0; side < std::size(sides); ++side) {
    if (property != sides[side]) continue;
    const size_t stroke = computed.borderStrokes[side];
    return stroke < std::size(names) ? names[stroke] : "none";
  }
  return {};
}

}  // namespace

peach_core_impl::CssScrollPresentation peach_core_impl::cssStyleScrollPresentation(CssHost& host, int slot) {
  const auto* element = host.style ? host.style->document.elementAt(slot) : nullptr;
  if (!element || !element->computed) return {};
  const auto& scroll = element->computed->scrollPresentation;
  using Overscroll = ScrollPresentation::Overscroll;
  return {uint8_t((scroll.overscroll[0] != Overscroll::None) |
                  ((scroll.overscroll[1] != Overscroll::None) << 1)),
          scroll.scrollbarWidth != ScrollPresentation::ScrollbarWidth::None,
          scroll.overflowAnchor, host.style->document.atoms().text(element->tag) == "#scroll",
          uint8_t((scroll.overscroll[0] == Overscroll::Auto) | ((scroll.overscroll[1] == Overscroll::Auto) << 1))};
}

std::optional<std::array<uint32_t, 2>> peach_core_impl::cssStyleCanvasSize(CssHost& host, int slot) {
  if (!host.style) return {};
  const auto& document = host.style->document;
  const auto* element = document.elementAt(slot);
  if (!element || !element->computed || document.atoms().text(element->tag) != "canvas") return {};
  const auto* size = element->computed->entry(StyleGroup::Box, PEACH_FIELD__cssReplacedSize);
  return std::array{uint32_t(size->value[0]), uint32_t(size->value[1])};
}

uint32_t peach_core_impl::cssSystemButton(CssHost& host, int slot) {
  const auto* element = host.style ? host.style->document.element(styleNode(host, slot)) : nullptr;
  if (!element || !element->computed) return 0;
  const auto* visibility = element->computed->entry(StyleGroup::Inherited, PEACH_FIELD_visibility);
  return visibility && visibility->value[0] != PEACH_ENUM_visibility_visible ? 0 : element->computed->systemButton;
}

size_t peach_core_impl::cssComputedValue(CssHost& host, int slot, const char* name, size_t nameSize,
                                             char* out, size_t capacity) {
  if (!host.style || !name) return 0;
  const std::string_view raw(name, nameSize);
  const auto emit = [&](std::string_view value) -> size_t {
    if (out && capacity >= value.size()) std::memcpy(out, value.data(), value.size());
    return value.size();
  };
  ++host.state.seen;
  if (raw.starts_with("--")) {
    host.settleLayout();
    const auto& style = *host.style;
    const auto node = styleNode(host, slot);
    if (!style.document.element(node)) return 0;
    const auto custom = style.queries.customValue(node, raw);
    if (!custom) return 0;
    return emit(serializeValue(trimValue(*custom)));
  }
  const std::string normalized = propertyName(raw);
  host.settleLayout();
  const auto& style = *host.style;
  const auto node = styleNode(host, slot);
  const auto* element = style.document.element(node);
  if (!element || !element->computed) return 0;
  const auto& computed = *element->computed;
  const std::string_view property = physicalProperty(normalized, computed.text().rtl);
  if (property == "overflow-anchor")
    return emit(computed.scrollPresentation.overflowAnchor ? "auto" : "none");
  if (property == "transform")
    return emit(computedTransform(host, node.slot, computed));
  if (property == "clip-path")
    return emit(computed.clipPath.value_or("none"));
  if (auto side = computedBorderSideStyle(computed, property))
    return emit(*side);
  if (auto animation = computedAnimationProperty(computed.animationList.get(), property))
    return emit(*animation);
  if (auto transition = computedTransitionProperty(computed.transitions.get(), property))
    return emit(*transition);
  const auto initial = computedInitial(property);
  const auto* described = cssProperty(property);
  if (!initial || !described) return 0;
  const auto display = displayOf(&computed);
  const auto tag = style.document.atoms().text(element->tag);
  const bool replaced = tag == "img" || tag == "canvas" || tag == "video" || tag == "svg";
  const bool laidOutBox = (display != PEACH_ENUM_display_inline || replaced) &&
      peach_layout::holdsNode(node.slot) && nodeRendered(host, node.slot);
  // cssom resolves used width and height in pixels for laid-out non-inline or replaced boxes
  if (laidOutBox && (property == "width" || property == "height")) {
    const auto* box = host.doubles(node.slot);
    const bool horizontal = property == "width";
    double extent = box[horizontal ? peach_scene::kWidth : peach_scene::kHeight];
    const auto* sizing = computed.entry(StyleGroup::Box, PEACH_FIELD_boxSizing);
    const bool borderBox = sizing && sizing->unit == PEACH_STYLE_NUMBER &&
        sizing->value[0] == PEACH_ENUM_boxSizing_border_box;
    if (!borderBox) {
      double content[4]{};
      host.contentInsets(node.slot, content, nullptr);
      extent = std::max(0.0, extent - (horizontal ? content[1] + content[3] : content[0] + content[2]));
    }
    return emit(blinkNumber(extent) + "px");
  }
  // cssom resolves percentage/calc padding to used pixels on laid-out boxes;
  // plain px and inline/unrendered padding fall through to computedValue
  if (laidOutBox) {
    static constexpr std::string_view paddings[]{"padding-top", "padding-right", "padding-bottom", "padding-left"};
    for (size_t side = 0; side < std::size(paddings); ++side) {
      if (property != paddings[side]) continue;
      const auto* entry = computed.entry(StyleGroup::Box, described->field);
      if (entry && (entry->unit == PEACH_STYLE_PERCENT || entry->unit == PEACH_STYLE_NUMBERS)) {
        double content[4]{}, border[4]{};
        host.contentInsets(node.slot, content, border);
        return emit(blinkNumber(std::max(0.0, content[side] - border[side])) + "px");
      }
      break;
    }
  }
  std::string_view initialValue = *initial;
  if (described->kind == PropertyKind::Minimum) {
    const auto* parent = style.document.elementAt(element->parent);
    const auto parentDisplay = parent ? displayOf(parent->computed.get()) : PEACH_ENUM_display_inline;
    if (parentDisplay == PEACH_ENUM_display_flex || parentDisplay == PEACH_ENUM_display_inline_flex ||
        parentDisplay == PEACH_ENUM_display_grid || parentDisplay == PEACH_ENUM_display_inline_grid)
      initialValue = "auto";
  }
  const auto sampled = sampledProperties(style, node.slot, host.now());
  const auto sample = std::ranges::find(sampled, described->field, &peach_style_entry::field);
  return emit(computedValue(computed, *described, initialValue,
                            sample == sampled.end() ? nullptr : &*sample));
}

void peach_core_impl::cssSetState(CssHost& host, int slot, uint32_t set, uint32_t clear) {
  if (host.style) {
    const auto before = cssReadState(host, slot);
    host.style->document.state(styleNode(host, slot), set, clear);
    if ((before ^ cssReadState(host, slot)) & peach::css::Checked) deriveDomElement(host, *host.style, slot);
    host.refresh();
  }
}

uint32_t peach_core_impl::cssReadState(CssHost& host, int slot) {
  const auto* element = host.style ? host.style->document.element(styleNode(host, slot)) : nullptr;
  return element ? element->state : 0;
}

#endif
