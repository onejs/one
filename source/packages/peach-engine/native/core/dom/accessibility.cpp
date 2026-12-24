// accessible names, descriptions, relations and live text over a scene-table
// host (accessibility.h), as the accessibility tree and HTML-AAM compute them
#include "accessibility.h"
#include "../peach_core_list.h"
#include "../accessibility/accessibility_record.h"
#include "../../scene_table.h"
#include "../../text/utf8.h"
#include <algorithm>
#include <bit>
#include <cmath>
#include <cstring>
#include <span>
#include <string>
#include <unordered_map>
#include <utility>

namespace peach_core_impl {
namespace {
namespace wire = peach::accessibility::wire;
using wire::kExtended;
using wire::kExtensionBytes;
using wire::kHasLabelFor;
using wire::kHtmlLabelShift;
using wire::kLiveOff;
using wire::kRelationCounts;
using wire::kSemantic;
using wire::kSemanticBytes;
using wire::word;
peach_accessibility_string string(const std::vector<uint8_t>& bytes, size_t at) {
  return wire::string(bytes.data(), at);
}
size_t extension(const std::vector<uint8_t>& bytes) {
  return wire::extension(bytes.data());
}
std::string_view textAt(const std::vector<uint8_t>& bytes, size_t at) {
  return wire::textAt(bytes.data(), at);
}
uint32_t htmlMetadata(const std::vector<uint8_t>& bytes) {
  return wire::htmlMetadata(bytes.data(), bytes.size());
}
bool hidden(const AccessibilityHost& host, int slot) {
  const auto& bytes = host.accessibility(slot);
  const auto& layout = host.authoredLayout(slot);
  return (!bytes.empty() && (word(bytes.data(), 0) & PEACH_ACCESSIBILITY_HIDDEN)) ||
    (layout.unit[peach_core_style::k_display] &&
     layout.value[peach_core_style::k_display] == peach_layout_style::kEnum_display_none);
}
// the order names shown elements below its node, the last of an id winning
void collectIDs(const AccessibilityHost& host, int parent, std::unordered_map<std::string_view, peach_node>& ids, unsigned depth = 0) {
  if (depth >= 512) return;
  for (int child = host.firstChild(parent); child >= 0;
       child = host.nextSibling(child)) {
    const auto& bytes = host.accessibility(child);
    if (!bytes.empty() && (word(bytes.data(), 0) & PEACH_ACCESSIBILITY_HIDDEN)) continue;
    if (!bytes.empty() && (word(bytes.data(), 0) & kExtended)) {
      const auto nativeID = string(bytes, 16 + size_t(word(bytes.data(), 3)) * 4);
      if (nativeID.len) {
        const auto found = ids.find({nativeID.utf8, nativeID.len});
        if (found != ids.end()) found->second = host.handle(child);
      }
    }
    collectIDs(host, child, ids, depth + 1);
  }
}
template <class Visit>
void eachBelow(const AccessibilityHost& host, int parent, const Visit& visit, unsigned depth = 0) {
  if (depth >= 512) return;
  for (int child = host.firstChild(parent); child >= 0;
       child = host.nextSibling(child)) {
    visit(child, host.accessibility(child));
    eachBelow(host, child, visit, depth + 1);
  }
}
std::string_view idOf(const std::vector<uint8_t>& bytes) {
  return bytes.empty() || !(word(bytes.data(), 0) & kExtended) ? std::string_view{} : textAt(bytes, extension(bytes) + 4);
}
std::string_view labelledID(const std::vector<uint8_t>& bytes) {
  const auto metadata = htmlMetadata(bytes);
  return (metadata >> kHtmlLabelShift) == PEACH_ACCESSIBILITY_HTML_LABEL && (metadata & kHasLabelFor)
    ? textAt(bytes, extension(bytes) + 28) : std::string_view{};
}
template <class Word>
uint64_t wordAt(std::string_view text, size_t at) {
  Word word;
  std::memcpy(&word, text.data() + at, sizeof word);
  return word;
}
// tells most ids of a page from the few asked for, sooner than a lookup, also where all begin and end alike
struct Marks {
  uint64_t lengths = 0, texts = 0;
  void add(std::string_view id) {
    lengths |= length(id);
    texts |= text(id);
  }
  bool mayHold(std::string_view id) const { return (lengths & length(id)) && (texts & text(id)); }

 private:
  static uint64_t length(std::string_view id) { return uint64_t{1} << (id.size() & 63); }
  static uint64_t text(std::string_view id) {
    const size_t size = id.size();
    if (!size) return 0;
    const uint64_t mixed = size >= 8
      ? wordAt<uint64_t>(id, 0) ^ std::rotl(wordAt<uint64_t>(id, size / 2 - 4), 21) ^ std::rotl(wordAt<uint64_t>(id, size - 8), 42)
      : size >= 4 ? wordAt<uint32_t>(id, 0) << 32 | wordAt<uint32_t>(id, size - 4)
      : uint64_t{uint8_t(id.front())} << 16 | uint64_t{uint8_t(id[size / 2])} << 8 | uint8_t(id.back());
    return uint64_t{1} << (mixed * 0x9E3779B97F4A7C15 >> 58);
  }
};
// a walk that lists every id costs as much as a few that look for one, so it pays only once many ask for an id each
constexpr uint32_t kWalksBeforeListing = 8;
size_t bucketOf(const AccessibilityIndex::Part& part, std::string_view id) {
  return std::hash<std::string_view>{}(id) & (part.buckets.size() - 1);
}
template <class ID>
void listEveryID(const AccessibilityHost& host, int root, AccessibilityIndex::Part& part, const ID& idIn) {
  eachBelow(host, root, [&](int slot, const std::vector<uint8_t>& bytes) {
    if (const auto id = idIn(bytes); !id.empty()) part.listed.push_back({id, host.handle(slot), -1});
  });
  part.buckets.assign(std::bit_ceil(part.listed.size() + 1), -1);
  // from the last, so that a bucket leads through its elements in the tree's order
  for (int at = int(part.listed.size()) - 1; at >= 0; --at)
    part.listed[at].next = std::exchange(part.buckets[bucketOf(part, part.listed[at].id)], at);
}
// a changed tree is walked once for the ids asked for in the last one, and again for an id nothing asked for there
template <class ID>
const AccessibilityIndex::Matches& matching(const AccessibilityHost& host, int root, AccessibilityIndex::Part& part,
    std::span<const std::string_view> asked, const ID& idIn) {
  const AccessibilityIndex::Reading now{root, host.topologyRevision(), host.accessibilityRevision()};
  bool searches = std::exchange(part.read, now) != now;
  // of the ids this walk looks for
  Marks marks;
  if (searches) {
    part.walks = 0;
    part.listed.clear();
    part.buckets.clear();
    std::erase_if(part.byID, [](const auto& match) { return !match.second.asked; });
    for (auto& [id, match] : part.byID) {
      match.nodes.clear();
      match.walk = 1;
      match.asked = false;
      marks.add(id);
    }
  }
  const uint32_t walk = part.walks + 1;
  for (const auto id : asked) {
    auto match = part.byID.find(id);
    if (match == part.byID.end()) {
      match = part.byID.emplace(id, AccessibilityIndex::Match{.walk = walk}).first;
      marks.add(id);
      searches = true;
    }
    match->second.asked = true;
  }
  if (!searches) return part.byID;
  if (walk <= kWalksBeforeListing) {
    part.walks = walk;
    eachBelow(host, root, [&](int slot, const std::vector<uint8_t>& bytes) {
      const auto id = idIn(bytes);
      if (!marks.mayHold(id)) return;
      const auto match = part.byID.find(id);
      if (match != part.byID.end() && match->second.walk == walk) match->second.nodes.push_back(host.handle(slot));
    });
    return part.byID;
  }
  if (part.buckets.empty()) listEveryID(host, root, part, idIn);
  for (const auto id : asked) {
    auto& match = part.byID.find(id)->second;
    if (match.walk != walk) continue;
    match.walk = 0;
    for (int at = part.buckets[bucketOf(part, id)]; at >= 0; at = part.listed[at].next)
      if (part.listed[at].id == id) match.nodes.push_back(part.listed[at].node);
  }
  return part.byID;
}
// whether a node stands before another of its tree, as a parent does before its children
bool precedes(const AccessibilityHost& host, int node, int other) {
  const auto path = [&](int from) {
    std::vector<int> slots;
    for (int at = from; at >= 0; at = host.parent(at)) slots.push_back(at);
    return slots;
  };
  auto above = path(node), aboveOther = path(other);
  while (!above.empty() && !aboveOther.empty() && above.back() == aboveOther.back()) {
    above.pop_back();
    aboveOther.pop_back();
  }
  if (above.empty() || aboveOther.empty()) return above.empty();
  for (int sibling = above.back(); sibling >= 0; sibling = host.nextSibling(sibling))
    if (sibling == aboveOther.back()) return true;
  return false;
}
// the elements a relation's ids name, in the order it lists them
std::vector<peach_node> related(const AccessibilityHost& host, int slot, uint32_t relation) {
  const auto& bytes = host.accessibility(slot);
  if (bytes.empty() || !(word(bytes.data(), 0) & kExtended)) return {};
  const size_t base = extension(bytes);
  const bool semantic = word(bytes.data(), 0) & kSemantic;
  if (!semantic && relation >= 3) return {};
  size_t first = base + (semantic ? kSemanticBytes : kExtensionBytes) / 4 + size_t(word(bytes.data(), base + 7)) * 2;
  for (uint32_t before = 0; before < relation; ++before) first += size_t(word(bytes.data(), base + kRelationCounts[before])) * 2;
  const size_t count = word(bytes.data(), base + kRelationCounts[relation]);
  if (!count) return {};
  int root = slot;
  for (int parent = slot; parent >= 0; parent = host.parent(parent)) root = parent;
  std::vector<std::string_view> asked(count);
  for (size_t index = 0; index < count; ++index) asked[index] = textAt(bytes, first + index * 2);
  const auto& matches = matching(host, root, host.index().ids, asked, idOf);
  std::vector<peach_node> nodes;
  for (const auto id : asked) {
    // the first element with an id has it
    const auto& found = matches.find(id)->second.nodes;
    if (!found.empty() && std::find(nodes.begin(), nodes.end(), found.front()) == nodes.end()) nodes.push_back(found.front());
  }
  return nodes;
}
// a hidden element still names the element that refers to it
void label(const AccessibilityHost& host, int slot, std::string& out, std::string_view separator,
    bool includeHidden = false, int excluded = -1, unsigned depth = 0) {
  if (slot < 0 || depth >= 512) return;
  const auto& bytes = host.accessibility(slot);
  if (slot == excluded || (!includeHidden && hidden(host, slot))) return;
  const auto named = bytes.empty() ? peach_accessibility_string{} : string(bytes, 4);
  std::string_view paragraphText;
  const bool paragraph = !named.len && host.kind(slot) == PEACH_NODE_TEXT && host.paragraph(slot, paragraphText);
  const auto text = named.len ? std::string_view(named.utf8, named.len)
    : paragraph && !paragraphText.empty() ? paragraphText
    : host.text(slot);
  if (!text.empty()) {
    // text that already ends or starts with a space joins as it stands
    if (!out.empty() && !(separator == " " && (out.back() == ' ' || text.front() == ' '))) out.append(separator);
    out.append(text);
  }
  if (named.len || paragraph) return;
  for (int child = host.firstChild(slot); child >= 0;
       child = host.nextSibling(child)) label(host, child, out, separator, includeHidden, excluded, depth + 1);
}
bool hiddenInTree(const AccessibilityHost& host, int slot) {
  for (int ancestor = slot; ancestor >= 0; ancestor = host.parent(ancestor))
    if (hidden(host, ancestor)) return true;
  return false;
}
std::vector<peach_node> hostLabels(const AccessibilityHost& host, int slot) {
  const auto& bytes = host.accessibility(slot);
  const uint32_t kind = htmlMetadata(bytes) >> kHtmlLabelShift;
  const auto handle = [&](int index) { return host.handle(index); };
  if (kind == PEACH_ACCESSIBILITY_HTML_FIELDSET) {
    for (int child = host.firstChild(slot); child >= 0;
         child = host.nextSibling(child))
      if ((htmlMetadata(host.accessibility(child)) >> kHtmlLabelShift) == PEACH_ACCESSIBILITY_HTML_LEGEND)
        return {handle(child)};
  }
  if (kind != PEACH_ACCESSIBILITY_HTML_LABELABLE) return {};
  int enclosing = -1;
  int root = slot;
  for (int parent = host.parent(slot); parent >= 0;
       parent = host.parent(parent)) {
    root = parent;
    const auto metadata = htmlMetadata(host.accessibility(parent));
    if (enclosing < 0 && (metadata >> kHtmlLabelShift) == PEACH_ACCESSIBILITY_HTML_LABEL &&
        !(metadata & kHasLabelFor)) enclosing = parent;
  }
  const auto id = textAt(bytes, extension(bytes) + 4);
  if (id.empty()) return enclosing < 0 ? std::vector<peach_node>{} : std::vector<peach_node>{handle(enclosing)};
  auto labels = matching(host, root, host.index().labels, {&id, 1}, labelledID).find(id)->second.nodes;
  // the label around the control takes its own place among those for its id
  if (enclosing >= 0 && enclosing != root)
    labels.insert(std::partition_point(labels.begin(), labels.end(),
        [&](peach_node label) { return precedes(host, host.resolve(label), enclosing); }), handle(enclosing));
  return labels;
}
std::string relatedText(const AccessibilityHost& host, const std::vector<peach_node>& nodes, int excluded = -1) {
  std::string text;
  for (const auto node : nodes) {
    const int target = host.resolve(node);
    if (target < 0) continue;
    std::string part;
    label(host, target, part, " ", hiddenInTree(host, target), excluded);
    if (part.empty()) continue;
    if (!text.empty()) text.push_back(' ');
    text.append(part);
  }
  return text;
}
size_t copy(std::string_view text, char* out, size_t cap) {
  if (out && cap) std::memcpy(out, text.data(), std::min(cap, text.size()));
  return text.size();
}
// react's useId forms: :r0: (18), «r0» (19.0) and _r_0_ (19.1)
bool generatedId(std::string_view id) {
  return (id.size() > 2 && id.front() == ':' && id.back() == ':') || id.starts_with("\xC2\xAB") ||
    (id.size() > 3 && (id.starts_with("_r_") || id.starts_with("_R_")) && id.back() == '_');
}
}  // namespace

size_t accessibilityRecordBytes(const AccessibilityHost& host, int slot, uint8_t* out,
                                size_t cap) {
  const auto& bytes = host.accessibility(slot);
  if (out && !bytes.empty()) std::memcpy(out, bytes.data(), std::min(cap, bytes.size()));
  return bytes.size();
}

peach_status accessibilityRead(const AccessibilityHost& host, int slot, peach_accessibility_record* out) {
  if (!out) return PEACH_E_INVALID;
  *out = {};
  for (int ancestor = slot; ancestor >= 0; ancestor = host.parent(ancestor)) {
    peach_list_row_record row;
    if (peach_list_row_read(host.core(), host.handle(ancestor), &row) == PEACH_OK) {
      out->set_size = row.count;
      out->position_in_set = row.index + 1;
      break;
    }
  }
  const auto& bytes = host.accessibility(slot);
  wire::decodeRecord(bytes.data(), bytes.size(), out);
  // a cell takes its row's aria-rowindex, up to the grid
  if (out->column_index && !out->row_index)
    for (int ancestor = host.parent(slot); ancestor >= 0; ancestor = host.parent(ancestor)) {
      peach_accessibility_record row{};
      const auto& rowBytes = host.accessibility(ancestor);
      wire::decodeRecord(rowBytes.data(), rowBytes.size(), &row);
      if (row.row_index || row.row_count || row.column_count) {
        out->row_index = row.row_index;
        break;
      }
    }
  return PEACH_OK;
}

peach_status accessibilityActionRead(const AccessibilityHost& host, int slot, uint32_t action,
                                     peach_accessibility_action* out) {
  const auto& bytes = host.accessibility(slot);
  return wire::readAction(bytes.data(), bytes.size(), action, out);
}

size_t accessibilityLabel(const AccessibilityHost& host, int slot, char* out, size_t cap) {
  const auto& bytes = host.accessibility(slot);
  const bool group = host.device().personality == PEACH_PERSONALITY_IOS && !bytes.empty() &&
    (word(bytes.data(), 0) & PEACH_ACCESSIBILITY_GROUP);
  std::string text = relatedText(host, related(host, slot, PEACH_ACCESSIBILITY_LABELLED_BY));
  if (!text.empty()) return copy(text, out, cap);
  if (!bytes.empty()) {
    const auto named = textAt(bytes, 4);
    if (!named.empty()) return copy(std::string(named), out, cap);
    text = relatedText(host, hostLabels(host, slot), slot);
    if (!text.empty()) return copy(text, out, cap);
    if (word(bytes.data(), 2)) return 0;
    if (word(bytes.data(), 0) & kSemantic) {
      const auto role = textAt(bytes, extension(bytes) + 20);
      constexpr std::string_view contents[] = {"button", "cell", "checkbox", "columnheader", "gridcell",
        "heading", "link", "menuitem", "menuitemcheckbox", "menuitemradio", "option", "radio",
        "row", "rowheader", "switch", "tab", "tooltip", "treeitem"};
      if (!role.empty() && std::find(std::begin(contents), std::end(contents), role) == std::end(contents)) return 0;
    }
  }
  label(host, slot, text, group ? ", " : " ");
  return copy(text, out, cap);
}

size_t accessibilityDescription(const AccessibilityHost& host, int slot, char* out, size_t cap) {
  std::string text = relatedText(host, related(host, slot, PEACH_ACCESSIBILITY_DESCRIBED_BY));
  const auto& bytes = host.accessibility(slot);
  if (text.empty() && !bytes.empty()) {
    const auto hint = string(bytes, 6);
    text.assign(hint.utf8, hint.len);
  }
  return copy(text, out, cap);
}

size_t accessibilityText(const AccessibilityHost& host, int slot, char* out, size_t cap) {
  std::string text;
  label(host, slot, text, " ");
  return copy(text, out, cap);
}

void accessibilityLiveContent(const AccessibilityHost& host, int slot, peach_accessibility_text_visitor visit,
                              void* user) {
  const auto walk = [&](auto&& self, int at, unsigned depth) -> void {
    if (at < 0 || depth >= 512 || hidden(host, at)) return;
    const auto& bytes = host.accessibility(at);
    if (!bytes.empty() && at != slot &&
        ((word(bytes.data(), 0) & (PEACH_ACCESSIBILITY_LIVE_POLITE | PEACH_ACCESSIBILITY_LIVE_ASSERTIVE)) ||
         (htmlMetadata(bytes) & kLiveOff))) return;
    const int first = host.firstChild(at);
    const auto name = bytes.empty() || (at == slot && first >= 0)
      ? std::string_view{} : textAt(bytes, 4);
    if (!name.empty() || host.kind(at) == PEACH_NODE_TEXT) {
      std::string text;
      label(host, at, text, " ");
      if (!text.empty()) visit(user, host.handle(at), {text.data(), text.size()});
      return;
    }
    for (int child = first; child >= 0; child = host.nextSibling(child)) self(self, child, depth + 1);
  };
  walk(walk, slot, 0);
}

size_t accessibilityLiveText(const AccessibilityHost& host, int slot, char* out, size_t cap) {
  std::string text;
  accessibilityLiveContent(host, slot, [](void* data, peach_node, peach_accessibility_string part) {
    if (!part.utf8 || !part.len) return;
    auto& joined = *static_cast<std::string*>(data);
    if (!joined.empty() && joined.back() != ' ' && part.utf8[0] != ' ') joined.push_back(' ');
    joined.append(part.utf8, part.len);
  }, &text);
  return copy(text, out, cap);
}

size_t accessibilityRelation(const AccessibilityHost& host, int slot, uint32_t relation, peach_node* out,
                             size_t cap) {
  if (relation >= PEACH_ACCESSIBILITY_RELATIONS) return 0;
  auto nodes = related(host, slot, relation);
  if (nodes.empty() && relation == PEACH_ACCESSIBILITY_LABELLED_BY) {
    const auto& bytes = host.accessibility(slot);
    if (!bytes.empty() && textAt(bytes, 4).empty()) nodes = hostLabels(host, slot);
  }
  if (out) std::copy_n(nodes.begin(), std::min(cap, nodes.size()), out);
  return nodes.size();
}

size_t accessibilityOrder(const AccessibilityHost& host, int slot, peach_node* out, size_t cap) {
  if (!out || !cap) return 0;
  const auto& bytes = host.accessibility(slot);
  if (bytes.empty() || !(word(bytes.data(), 0) & kExtended)) return 0;
  const size_t base = 12 + size_t(word(bytes.data(), 3)) * 4;
  const size_t count = word(bytes.data(), base + 7);
  if (!count) return 0;
  const size_t extensionBytes = word(bytes.data(), 0) & kSemantic ? kSemanticBytes : kExtensionBytes;
  const auto orderedID = [&](size_t index) {
    const auto id = string(bytes, base + extensionBytes / 4 + index * 2);
    return std::string_view(id.utf8, id.len);
  };
  std::unordered_map<std::string_view, peach_node> resolved;
  for (size_t index = 0; index < count; ++index) resolved.emplace(orderedID(index), 0);
  collectIDs(host, slot, resolved);
  size_t written = 0;
  for (size_t index = 0; index < count && written < cap; ++index)
    if (const auto found = resolved.find(orderedID(index)); found != resolved.end() && found->second)
      out[written++] = found->second;
  return written;
}

peach_status accessibilityPerform(AccessibilityHost& host, int slot, uint32_t action) {
  peach_accessibility_record record;
  const auto status = accessibilityRead(host, slot, &record);
  if (status != PEACH_OK) return status;
  if (!wire::canPerform(record, action)) return PEACH_E_INVALID;
  host.performed(host.handle(slot), action);
  return PEACH_OK;
}

void interactionApply(InteractionTags& tags, int slot, uint32_t flags, const uint8_t* bytes, size_t length) {
  if (!bytes && length) return;
  if (!length && !(flags & PEACH_INTERACTION_IGNORE)) {
    tags.erase(slot);
    return;
  }
  auto& tag = tags[slot];
  tag.id.assign(bytes ? reinterpret_cast<const char*>(bytes) : "", length);
  tag.ignore = flags & PEACH_INTERACTION_IGNORE;
}

peach_status interactionValidate(uint32_t flags, const void* id, size_t length) {
  return (length && !id) || (flags & ~uint32_t(PEACH_INTERACTION_IGNORE)) ||
      (length && !validUtf8(static_cast<const char*>(id), length))
    ? PEACH_E_INVALID : PEACH_OK;
}

peach_interaction_source interactionTarget(const AccessibilityHost& host, const InteractionTags& tags, int slot,
                                           char* out, size_t cap, size_t* length) {
  if (length) *length = 0;
  std::string_view id, testId;
  for (int at = slot; at >= 0; at = host.parent(at)) {
    if (const auto tag = tags.find(at); tag != tags.end()) {
      if (tag->second.ignore) return PEACH_INTERACTION_SOURCE_IGNORED;
      if (!tag->second.id.empty()) {
        if (length) *length = copy(tag->second.id, out, cap);
        return PEACH_INTERACTION_SOURCE_ONE_ID;
      }
    }
    const auto& bytes = host.accessibility(at);
    if (bytes.empty() || (id.size() && testId.size())) continue;
    const auto identifier = textAt(bytes, 10);
    std::string_view nativeId;
    if (word(bytes.data(), 0) & kExtended) nativeId = textAt(bytes, extension(bytes) + 4);
    if (id.empty() && !nativeId.empty() && !generatedId(nativeId)) id = nativeId;
    if (testId.empty() && !identifier.empty() && identifier != nativeId) testId = identifier;
  }
  const auto found = id.empty() ? testId : id;
  if (found.empty()) return PEACH_INTERACTION_SOURCE_NONE;
  if (length) *length = copy(found, out, cap);
  return id.empty() ? PEACH_INTERACTION_SOURCE_TEST_ID : PEACH_INTERACTION_SOURCE_ID;
}

}  // namespace peach_core_impl
