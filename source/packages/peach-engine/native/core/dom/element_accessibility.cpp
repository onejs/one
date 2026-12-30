// off the paint path: compiled for size in every build, as the gpu builds already are (the cpu build is -O3)
#pragma clang attribute push (__attribute__((minsize)), apply_to = function)
#include "element_accessibility.h"

#include "../accessibility/accessibility_record.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <optional>
#include <string>
#include <string_view>

namespace peach_core_impl {
namespace {

using Text = std::optional<std::string_view>;

bool oneOf(std::string_view value, std::initializer_list<std::string_view> set) {
  for (const auto item : set)
    if (value == item) return true;
  return false;
}

std::string lower(std::string_view value) {
  std::string out(value);
  for (auto& c : out)
    if (c >= 'A' && c <= 'Z') c = char(c - 'A' + 'a');
  return out;
}

bool isSpace(char c) { return c == ' ' || (c >= '\t' && c <= '\r'); }

std::string_view trim(std::string_view value) {
  while (!value.empty() && isSpace(value.front())) value.remove_prefix(1);
  while (!value.empty() && isSpace(value.back())) value.remove_suffix(1);
  return value;
}

Text nextToken(std::string_view& rest) {
  while (!rest.empty() && isSpace(rest.front())) rest.remove_prefix(1);
  if (rest.empty()) return std::nullopt;
  size_t end = 1;
  while (end < rest.size() && !isSpace(rest[end])) ++end;
  const auto token = rest.substr(0, end);
  rest.remove_prefix(end);
  return token;
}

std::vector<std::string_view> tokens(Text value) {
  std::vector<std::string_view> out;
  if (value)
    while (auto token = nextToken(*value)) out.push_back(*token);
  return out;
}

// Number(text) for the numbers React writes into attributes
std::optional<double> number(Text value) {
  if (!value) return std::nullopt;
  const auto text = trim(*value);
  if (text.empty()) return 0.0;
  std::string copy(text);
  char* end = nullptr;
  const double parsed = std::strtod(copy.c_str(), &end);
  if (end != copy.c_str() + copy.size()) return std::nullopt;
  return parsed;
}

constexpr std::string_view kAriaRoles[] = {
    "alert", "alertdialog", "application", "article", "banner", "blockquote", "button", "caption",
    "cell", "checkbox", "code", "columnheader", "combobox", "complementary", "contentinfo",
    "definition", "deletion", "dialog", "directory", "document", "emphasis", "feed", "figure",
    "form", "generic", "grid", "gridcell", "group", "heading", "img", "insertion", "link", "list",
    "listbox", "listitem", "log", "main", "marquee", "math", "menu", "menubar", "menuitem",
    "menuitemcheckbox", "menuitemradio", "meter", "navigation", "none", "note", "option",
    "paragraph", "presentation", "progressbar", "radio", "radiogroup", "region", "row",
    "rowgroup", "rowheader", "scrollbar", "search", "searchbox", "separator", "slider",
    "spinbutton", "status", "strong", "subscript", "superscript", "switch", "tab", "table",
    "tablist", "tabpanel", "term", "textbox", "time", "timer", "toolbar", "tooltip", "tree",
    "treegrid", "treeitem"};
static_assert(std::ranges::is_sorted(kAriaRoles));

std::string_view implicitRole(std::string_view tag) {
  static constexpr std::pair<std::string_view, std::string_view> kImplicit[] = {
      {"article", "article"}, {"blockquote", "blockquote"}, {"button", "button"},
      {"code", "code"}, {"dd", "definition"}, {"del", "deletion"}, {"details", "group"},
      {"dialog", "dialog"}, {"dl", "DescriptionList"}, {"dt", "term"}, {"em", "emphasis"},
      {"fieldset", "group"}, {"figure", "figure"}, {"form", "form"}, {"address", "group"},
      {"hgroup", "group"}, {"hr", "separator"}, {"ins", "insertion"}, {"li", "listitem"},
      {"main", "main"}, {"mark", "mark"}, {"menu", "list"}, {"meter", "meter"},
      {"nav", "navigation"}, {"ol", "list"}, {"optgroup", "group"}, {"option", "option"},
      {"output", "status"}, {"p", "paragraph"}, {"progress", "progressbar"},
      {"search", "search"}, {"strong", "strong"}, {"sub", "subscript"},
      {"sup", "superscript"}, {"time", "time"}, {"textarea", "textbox"}, {"ul", "list"}};
  for (const auto& [name, role] : kImplicit)
    if (name == tag) return role;
  return "generic";
}

bool heading(std::string_view tag) {
  return tag.size() == 2 && tag[0] == 'h' && tag[1] >= '1' && tag[1] <= '6';
}

constexpr uint64_t attrBit(DomAttribute name) { return uint64_t{1} << name.index; }

constexpr uint64_t kNonA11yAttributes =
    attrBit("contenteditable") | attrBit("data-one-id") | attrBit("data-one-ignore") |
    attrBit("tabindex");

constexpr uint64_t kIdentityAndVisibility =
    attrBit("data-testid") | attrBit("id") | attrBit("lang") |
    attrBit("aria-hidden") | attrBit("hidden") | attrBit("inert");

constexpr uint64_t kRangeAttributes =
    attrBit("aria-valuenow") | attrBit("value") | attrBit("defaultvalue") | attrBit("type");

std::string_view role(const DomElementFacts& facts, std::string_view tag) {
  if (facts.hasAttribute("role")) {
    auto roles = facts.attribute("role").value_or("");
    while (auto token = nextToken(roles)) {
      const auto lowered = lower(*token);
      const auto found = std::ranges::lower_bound(kAriaRoles, std::string_view(lowered));
      if (found != std::end(kAriaRoles) && *found == lowered)
        return *found == "img" ? "image" : *found == "presentation" ? "none" : *found;
    }
  }
  if (heading(tag)) return "heading";
  const auto labelled = [&] {
    const auto label = facts.attribute("aria-label");
    const auto by = facts.attribute("aria-labelledby");
    return (label && !label->empty()) || (by && !by->empty());
  };
  if (tag == "a") return facts.hasAttribute("href") ? "link" : "generic";
  if (tag == "img") return facts.attribute("alt") == "" ? "none" : "image";
  if (tag == "input") {
    const auto type = lower(facts.attribute("type").value_or(""));
    const auto list = facts.attribute("list");
    const bool listed = list && !list->empty();
    if (type == "hidden") return "none";
    if (oneOf(type, {"button", "submit", "reset", "image"})) return "button";
    if (type == "checkbox") return "checkbox";
    if (type == "radio") return "radio";
    if (type == "range") return "slider";
    if (type == "number") return "spinbutton";
    if (type == "search") return listed ? "combobox" : "searchbox";
    if (type == "password") return "textbox";
    return listed ? "combobox" : "textbox";
  }
  if (tag == "select")
    return facts.hasAttribute("multiple") || number(facts.attribute("size")).value_or(0) > 1
        ? "listbox" : "combobox";
  if (tag == "header")
    return facts.withinAncestor({"article", "aside", "main", "nav", "section"}) ? "sectionheader"
                                                                                 : "banner";
  if (tag == "footer")
    return facts.withinAncestor({"article", "aside", "main", "nav", "section"}) ? "sectionfooter"
                                                                                 : "contentinfo";
  if (tag == "aside")
    return labelled() || !facts.withinAncestor({"article", "aside", "nav", "section"})
        ? "complementary" : "generic";
  if (tag == "section") return labelled() ? "region" : "generic";
  return implicitRole(tag);
}

bool in(std::string_view value, std::string_view spaced) {
  if (value.empty()) return false;
  for (size_t at = spaced.find(value); at != std::string_view::npos; at = spaced.find(value, at + 1)) {
    const size_t end = at + value.size();
    if ((at == 0 || spaced[at - 1] == ' ') && (end == spaced.size() || spaced[end] == ' ')) return true;
  }
  return false;
}

constexpr std::string_view kRequirable =
    "checkbox columnheader combobox gridcell listbox radiogroup rowheader searchbox spinbutton "
    "textbox tree treegrid";
constexpr std::string_view kReadOnly =
    "checkbox columnheader combobox grid gridcell listbox radiogroup rowheader searchbox slider "
    "spinbutton switch textbox treegrid";
constexpr std::string_view kMultiselect = "grid listbox tablist tree treegrid";
constexpr std::string_view kPositioned =
    "article associationlistitem comment listitem menuitem menuitemcheckbox menuitemradio option "
    "radio row tab treeitem";
constexpr std::string_view kGrid = "grid table treegrid";
constexpr std::string_view kGridCell = "cell columnheader gridcell rowheader";
constexpr std::string_view kCheckable =
    "checkbox menuitemcheckbox menuitemradio option radio switch treeitem";
constexpr std::string_view kSelectable = "columnheader gridcell option row rowheader tab treeitem";
constexpr std::string_view kExpandable =
    "application button checkbox columnheader combobox gridcell link listbox menuitem "
    "menuitemcheckbox menuitemradio row rowheader switch tab treeitem";
constexpr std::string_view kRanged = "meter progressbar scrollbar separator slider spinbutton";
// webkit's ios wrapper keeps these roles containers whatever names them, so their content stays reachable
constexpr std::string_view kExposesChildren =
    "alert alertdialog application article dialog document feed figure listbox log menu menubar "
    "radiogroup tablist tabpanel toolbar tree";
constexpr std::string_view kActiveDescendant =
    "application combobox grid group listbox menu menubar radiogroup row searchbox tablist "
    "textbox toolbar tree treegrid";

// the default orientation of the roles that take one: 0 none, else the token
std::optional<uint32_t> orientedDefault(std::string_view role) {
  if (oneOf(role, {"combobox", "radiogroup", "treegrid"})) return 0;
  if (oneOf(role, {"listbox", "menu", "scrollbar", "tree"}))
    return PEACH_ACCESSIBILITY_ORIENTATION_VERTICAL;
  if (oneOf(role, {"menubar", "separator", "slider", "tablist", "toolbar"}))
    return PEACH_ACCESSIBILITY_ORIENTATION_HORIZONTAL;
  return std::nullopt;
}

std::string text(Text value) { return value ? lower(*value) : std::string(); }
bool on(Text value) {
  const auto lowered = text(value);
  return !lowered.empty() && lowered != "false";
}
std::optional<bool> ariaBoolean(Text value) {
  const auto lowered = text(value);
  if (lowered == "true") return true;
  if (lowered == "false") return false;
  return std::nullopt;
}
uint32_t positiveInt(Text value) {
  const auto parsed = number(value);
  return parsed && *parsed == std::floor(*parsed) && *parsed > 0 && *parsed <= 0x7fffffff
      ? uint32_t(*parsed) : 0;
}
uint32_t tokenIndex(std::initializer_list<std::string_view> table, std::string_view value) {
  uint32_t index = 1;
  for (const auto item : table) {
    if (item == value) return index;
    ++index;
  }
  return 0;
}
uint32_t stateCode(std::optional<bool> value) {
  return !value ? PEACH_ACCESSIBILITY_STATE_UNSET
                : *value ? PEACH_ACCESSIBILITY_STATE_TRUE : PEACH_ACCESSIBILITY_STATE_FALSE;
}

uint32_t trait(std::string_view role) {
  static constexpr std::pair<std::string_view, uint32_t> kTraits[] = {
      {"button", 1}, {"checkbox", 12}, {"heading", 5}, {"image", 3}, {"link", 2},
      {"menuitem", 1}, {"menuitemcheckbox", 12}, {"menuitemradio", 13}, {"progressbar", 16},
      {"radio", 13}, {"searchbox", 6}, {"slider", 7}, {"switch", 8}, {"tab", 10},
      {"tablist", 15}};
  for (const auto& [name, value] : kTraits)
    if (name == role) return value;
  return 0;
}

uint32_t containerType(std::string_view role) {
  if (oneOf(role, {"DescriptionList", "directory", "list"})) return 1;
  if (role == "group") return 4;
  if (oneOf(role, {"grid", "table", "treegrid"})) return 2;
  if (oneOf(role, {"banner", "complementary", "contentinfo", "form", "main", "navigation",
                   "region", "search"}))
    return 3;
  return 0;
}

// accessibility-record.ts accessibilityRecord for the fields an element sets
struct Record {
  uint32_t flags = 0, role = 0, container = 0;
  std::string_view label, hint, value, identifier, language, nativeID, semanticRole, labelFor;
  bool hasLabelFor = false, hasSemanticRole = false, liveOff = false, hasLanguage = false,
       hasNativeID = false;
  uint32_t htmlLabel = 0, states = 0, level = 0, relevant = 0, positionInSet = 0;
  int32_t setSize = 0;
  // aria-rowcount, aria-colcount, aria-rowindex, aria-colindex
  std::array<int32_t, 4> grid{};
  bool hasSetSize = false, hasPosition = false, hasRelevant = false, hasLevel = false;
  // disabled, selected, required, invalid, readOnly, multiselectable, atomic, busy
  std::array<std::optional<bool>, 8> booleans;
  std::optional<std::array<double, 3>> range;
  // labelledBy, describedBy, controls, activeDescendant, owns, errorMessage
  std::array<std::vector<std::string_view>, 6> related;
};

std::vector<uint8_t> encode(const Record& r) {
  namespace wire = peach::accessibility::wire;
  const bool semantic = r.hasSemanticRole || r.htmlLabel || r.hasSetSize || r.hasPosition ||
      std::ranges::any_of(r.grid, [](int32_t value) { return value != 0; }) ||
      r.hasRelevant || r.liveOff || !r.related[3].empty() || !r.related[4].empty() ||
      !r.related[5].empty() ||
      std::ranges::any_of(r.booleans, [](const auto& value) { return value.has_value(); });
  size_t idCount = 0;
  for (const auto& list : r.related) idCount += list.size();
  const bool extended = semantic || r.hasLanguage || r.hasNativeID || r.range || r.states ||
      r.hasLevel || idCount;
  constexpr size_t base = 48;
  const size_t orderOffset = base + (semantic ? wire::kSemanticBytes : wire::kExtensionBytes);
  const size_t header = extended ? orderOffset + idCount * 8 : base;
  std::vector<uint8_t> bytes(header);
  const auto put = [&](size_t at, uint32_t value) { std::memcpy(bytes.data() + at, &value, 4); };
  const auto putString = [&](size_t at, std::string_view value) {
    put(at, uint32_t(bytes.size()));
    put(at + 4, uint32_t(value.size()));
    bytes.insert(bytes.end(), value.begin(), value.end());
  };
  put(0, r.flags | (extended ? wire::kExtended : 0) | (semantic ? wire::kSemantic : 0));
  put(4, r.role);
  put(8, r.container);
  put(12, 0);
  putString(16, r.label);
  putString(24, r.hint);
  putString(32, r.value);
  putString(40, r.identifier);
  if (extended) {
    putString(base, r.language);
    putString(base + 8, {});
    putString(base + 16, r.nativeID);
    put(base + 28, 0);
    put(base + 56, r.states);
    put(base + 60, r.level);
    for (size_t index = 0; index < 3; ++index) put(base + 64 + index * 4, uint32_t(r.related[index].size()));
    if (semantic) {
      uint32_t booleans = (r.liveOff ? wire::kLiveOff : 0) | (r.hasLabelFor ? wire::kHasLabelFor : 0) |
          (r.htmlLabel << wire::kHtmlLabelShift);
      for (size_t index = 0; index < r.booleans.size(); ++index)
        if (r.booleans[index]) booleans |= (*r.booleans[index] ? 2u : 1u) << (index * 2);
      put(base + 76, booleans);
      putString(base + 80, r.semanticRole);
      const int32_t setSize = r.setSize;
      std::memcpy(bytes.data() + base + 88, &setSize, 4);
      put(base + 92, r.positionInSet);
      for (size_t index = 3; index < 6; ++index)
        put(base + 84 + index * 4, uint32_t(r.related[index].size()));
      put(base + 108, r.relevant);
      putString(base + 112, r.labelFor);
      std::memcpy(bytes.data() + base + 120, r.grid.data(), sizeof(r.grid));
    }
    size_t offset = orderOffset;
    for (const auto& list : r.related)
      for (const auto id : list) {
        putString(offset, id);
        offset += 8;
      }
    if (r.range) {
      put(base + 24, 1);
      std::memcpy(bytes.data() + base + 32, r.range->data(), sizeof(double) * 3);
    }
  }
  return bytes;
}

}  // namespace

std::vector<uint8_t> domElementAccessibility(const DomElementFacts& facts, bool listening) {
  const auto tag = facts.tag;
  const uint64_t a11yAttrs = facts.presentAttributes() & ~kNonA11yAttributes;
  const bool plain = tag == "div" || tag == "span";
  if (plain && !a11yAttrs && !(facts.hostFocus & kHostLayerHidden)) return {};

  Record r;
  const auto testId = facts.attribute("data-testid");
  const auto id = facts.attribute("id");
  r.identifier = testId ? *testId : id.value_or("");
  r.nativeID = id.value_or("");
  r.hasNativeID = id.has_value();
  r.language = facts.attribute("lang").value_or("");
  r.hasLanguage = facts.hasAttribute("lang");
  if (facts.hasAttribute("inert") || facts.hasAttribute("hidden") ||
      (facts.hostFocus & kHostLayerHidden) || text(facts.attribute("aria-hidden")) == "true")
    r.flags |= PEACH_ACCESSIBILITY_HIDDEN;

  if (plain && !(a11yAttrs & ~kIdentityAndVisibility)) {
    if (!r.flags && r.identifier.empty() && r.language.empty()) return {};
    return encode(r);
  }

  const auto type = facts.attribute("type");
  const auto loweredType = type ? lower(*type) : std::string();
  const bool nativeControl = (facts.hostFocus & kHostNativeControl) &&
      !(facts.drawsOwnControl && oneOf(loweredType, {"checkbox", "radio"}));
  const auto named = role(facts, tag);
  const uint32_t roleTrait = nativeControl ? 0 : trait(named);
  const uint32_t container = nativeControl ? 0 : containerType(named);
  r.role = roleTrait;
  r.container = container;
  if (named != "generic") {
    r.semanticRole = named;
    r.hasSemanticRole = true;
  }
  if (oneOf(tag, {"label", "legend", "fieldset"}))
    r.htmlLabel = tokenIndex({"label", "legend", "fieldset", "control"}, tag);
  else if (oneOf(tag, {"button", "input", "meter", "output", "progress", "select", "textarea"}) &&
           !(tag == "input" && loweredType == "hidden"))
    r.htmlLabel = PEACH_ACCESSIBILITY_HTML_LABELABLE;

  // ariaStates
  const auto pressed = text(facts.attribute("aria-pressed"));
  const auto popup = text(facts.attribute("aria-haspopup"));
  const auto invalidText = text(facts.attribute("aria-invalid"));
  uint32_t states = 0;
  if (named == "button" && !pressed.empty())
    states |= (pressed == "false" ? PEACH_ACCESSIBILITY_PRESSED_FALSE
               : pressed == "mixed" ? PEACH_ACCESSIBILITY_PRESSED_MIXED
                                    : PEACH_ACCESSIBILITY_PRESSED_TRUE);
  if (const auto current = text(facts.attribute("aria-current")); !current.empty()) {
    const auto code = tokenIndex({"true", "page", "step", "location", "date", "time", "false"}, current);
    states |= (code ? code : PEACH_ACCESSIBILITY_CURRENT_TRUE) << 2;
  }
  {
    uint32_t code = popup == "true" ? PEACH_ACCESSIBILITY_POPUP_MENU
        : tokenIndex({"menu", "listbox", "tree", "grid", "dialog", "false"}, popup);
    if (!code && named == "combobox") code = PEACH_ACCESSIBILITY_POPUP_LISTBOX;
    states |= code << 5;
  }
  if (const auto oriented = orientedDefault(named)) {
    const auto code = tokenIndex({"horizontal", "vertical"}, text(facts.attribute("aria-orientation")));
    states |= (code ? code : *oriented) << 8;
  }
  const auto ariaRequired = facts.hasAttribute("aria-required") && in(named, kRequirable)
      ? ariaBoolean(facts.attribute("aria-required")) : std::nullopt;
  std::optional<bool> invalid;
  if (!invalidText.empty())
    invalid = on(facts.attribute("aria-invalid")) &&
        (named == "textbox" || named == "searchbox" || !oneOf(invalidText, {"grammar", "spelling"}));
  const auto ariaReadOnly = facts.hasAttribute("aria-readonly") && in(named, kReadOnly)
      ? ariaBoolean(facts.attribute("aria-readonly")) : std::nullopt;
  const auto ariaMultiselectable =
      facts.hasAttribute("aria-multiselectable") && in(named, kMultiselect)
          ? ariaBoolean(facts.attribute("aria-multiselectable")) : std::nullopt;
  if (facts.hasAnyAttributes(attrBit("aria-setsize") | attrBit("aria-posinset")) &&
      in(named, kPositioned)) {
    const auto setSize = number(facts.attribute("aria-setsize"));
    if (setSize && *setSize == -1) {
      r.setSize = -1;
      r.hasSetSize = true;
    } else if (const auto size = positiveInt(facts.attribute("aria-setsize"))) {
      r.setSize = int32_t(size);
      r.hasSetSize = true;
    }
    if (const auto position = positiveInt(facts.attribute("aria-posinset"))) {
      r.positionInSet = position;
      r.hasPosition = true;
    }
  }
  if (in(named, kGrid)) {
    const auto count = [](Text value) { return number(value) == -1 ? -1 : int32_t(positiveInt(value)); };
    r.grid[0] = count(facts.attribute("aria-rowcount"));
    r.grid[1] = count(facts.attribute("aria-colcount"));
  }
  if (in(named, kGridCell) || named == "row") r.grid[2] = int32_t(positiveInt(facts.attribute("aria-rowindex")));
  if (in(named, kGridCell)) r.grid[3] = int32_t(positiveInt(facts.attribute("aria-colindex")));
  {
    std::optional<uint32_t> authored;
    if (const auto level = facts.attribute("aria-level")) {
      const std::string copy(trim(*level));
      char* end = nullptr;
      const long parsed = std::strtol(copy.c_str(), &end, 10);
      if (end != copy.c_str() && parsed >= 1)
        authored = uint32_t(std::min<long>(parsed, 0x7fffffff));
    }
    if (named == "heading") {
      r.level = authored && *authored <= 9 ? *authored : heading(tag) ? uint32_t(tag[1] - '0') : 2;
      r.hasLevel = true;
    } else if (in(named, "listitem row treeitem") && authored) {
      r.level = *authored;
      r.hasLevel = true;
    }
  }
  const auto requiredState = facts.hasAttribute("required") ? std::optional(true) : ariaRequired;
  if (requiredState.value_or(false)) states |= 1u << 10;
  if (invalid && *invalid) states |= 1u << 11;
  r.states = states;

  // relations
  r.related[0] = tokens(facts.attribute("aria-labelledby"));
  r.related[1] = tokens(facts.attribute("aria-describedby"));
  r.related[2] = tokens(facts.attribute("aria-controls"));
  if (facts.hasAttribute("aria-activedescendant") && in(named, kActiveDescendant)) {
    auto ids = facts.attribute("aria-activedescendant").value_or("");
    if (auto id = nextToken(ids)) r.related[3].push_back(*id);
  }
  r.related[4] = tokens(facts.attribute("aria-owns"));
  if (invalid && *invalid) r.related[5] = tokens(facts.attribute("aria-errormessage"));

  auto label = facts.attribute("aria-label");
  if (!label && tag == "img") label = facts.attribute("alt");
  r.label = label.value_or("");
  r.hint = facts.attribute("aria-description").value_or("");
  if (facts.hasAttribute("aria-valuetext") && in(named, kRanged))
    r.value = facts.attribute("aria-valuetext").value_or("");

  // checked: a checkable input's property, else aria-checked
  std::optional<std::string> checked;
  if (tag == "input" && (loweredType == "checkbox" || loweredType == "radio"))
    checked = facts.checked ? "true" : "false";
  else if (facts.hasAttribute("aria-checked") && in(named, kCheckable))
    checked = text(facts.attribute("aria-checked"));
  const auto expanded = facts.hasAttribute("aria-expanded") && in(named, kExpandable)
      ? text(facts.attribute("aria-expanded")) : std::string();
  std::optional<bool> selected;
  if ((facts.hasAttribute("aria-selected") || (tag == "option" && facts.hasAttribute("selected"))) &&
      in(named, kSelectable)) {
    selected = ariaBoolean(facts.attribute("aria-selected"));
    if (!selected && tag == "option" && facts.hasAttribute("selected")) selected = true;
  }
  const auto disabled = facts.hasAttribute("disabled")
      ? std::optional(true) : ariaBoolean(facts.attribute("aria-disabled"));
  std::optional<bool> readOnly = facts.hasAttribute("readonly") ? std::optional(true) : ariaReadOnly;
  std::optional<bool> multiselectable =
      tag == "select" && facts.hasAttribute("multiple") ? std::optional(true) : ariaMultiselectable;
  const auto busy = ariaBoolean(facts.attribute("aria-busy"));
  std::optional<std::string> live;
  if (const auto authored = facts.attribute("aria-live")) live = lower(*authored);
  else if (named == "alert") live = "assertive";
  else if (named == "status" || named == "log") live = "polite";
  auto atomic = ariaBoolean(facts.attribute("aria-atomic"));
  if (!atomic && (named == "alert" || named == "status")) atomic = true;
  {
    const auto relevance = facts.attribute("aria-relevant");
    uint32_t bits = 0;
    if (relevance) {
      const auto lowered = lower(trim(*relevance));
      const auto list = tokens(std::string_view(lowered));
      const auto has = [&](std::string_view token) {
        return std::ranges::find(list, token) != list.end();
      };
      bits = has("all") ? 7
          : (has("additions") ? 1u : 0u) | (has("removals") ? 2u : 0u) | (has("text") ? 4u : 0u);
    }
    if (bits) {
      r.relevant = bits;
      r.hasRelevant = true;
    } else if (live && *live != "off") {
      r.relevant = PEACH_ACCESSIBILITY_RELEVANT_ADDITIONS | PEACH_ACCESSIBILITY_RELEVANT_TEXT;
      r.hasRelevant = true;
    }
  }
  if (facts.hasAnyAttributes(kRangeAttributes) && in(named, kRanged)) {
    const auto min = facts.hasAttribute("aria-valuemin") ? number(facts.attribute("aria-valuemin"))
        : facts.hasAttribute("min") ? number(facts.attribute("min")) : std::optional(0.0);
    const auto max = facts.hasAttribute("aria-valuemax") ? number(facts.attribute("aria-valuemax"))
        : facts.hasAttribute("max") ? number(facts.attribute("max")) : std::optional(100.0);
    std::optional<double> now;
    if (facts.hasAttribute("aria-valuenow")) now = number(facts.attribute("aria-valuenow"));
    else if (oneOf(tag, {"input", "progress", "meter"})) {
      const auto source = facts.hasAttribute("value") ? facts.attribute("value") : facts.attribute("defaultvalue");
      if (source) now = number(source);
      else if (tag == "input" && loweredType == "range" && min && max) now = (*min + *max) / 2;
      else now = NAN;
    }
    if (now && min && max && std::isfinite(*min) && std::isfinite(*max) && std::isfinite(*now))
      r.range = std::array{*min, *max, *now};
  }

  uint32_t flags = r.flags;
  const bool labelled = !r.label.empty() || !r.related[0].empty();
  // an option has no trait of its own, but its children are presentational
  if (!nativeControl && !in(named, kExposesChildren) &&
      (roleTrait || named == "option" || (labelled && !container)))
    flags |= PEACH_ACCESSIBILITY_ELEMENT;
  if (!nativeControl && named == "slider") flags |= PEACH_ACCESSIBILITY_ADJUST;
  if (text(facts.attribute("aria-modal")) == "true") flags |= PEACH_ACCESSIBILITY_MODAL;
  if (disabled.value_or(false)) flags |= PEACH_ACCESSIBILITY_DISABLED;
  if (selected.value_or(false)) flags |= PEACH_ACCESSIBILITY_SELECTED;
  if (busy.value_or(false)) flags |= PEACH_ACCESSIBILITY_BUSY;
  if (checked) {
    if (*checked == "true") flags |= PEACH_ACCESSIBILITY_CHECKED;
    else if (*checked == "mixed" && !oneOf(named, {"radio", "menuitemradio", "switch"}))
      flags |= PEACH_ACCESSIBILITY_MIXED;
    else if (*checked == "false" || *checked == "mixed") flags |= PEACH_ACCESSIBILITY_UNCHECKED;
  }
  if (expanded == "true") flags |= PEACH_ACCESSIBILITY_EXPANDED;
  else if (expanded == "false") flags |= PEACH_ACCESSIBILITY_COLLAPSED;
  if (live == "polite") flags |= PEACH_ACCESSIBILITY_LIVE_POLITE;
  else if (live == "assertive") flags |= PEACH_ACCESSIBILITY_LIVE_ASSERTIVE;
  constexpr uint32_t kLinkTrait = 2;
  if (listening && (roleTrait == PEACH_ACCESSIBILITY_ROLE_BUTTON || roleTrait == kLinkTrait ||
                    roleTrait == PEACH_ACCESSIBILITY_ROLE_SWITCH ||
                    roleTrait == PEACH_ACCESSIBILITY_ROLE_CHECKBOX ||
                    roleTrait == PEACH_ACCESSIBILITY_ROLE_RADIO ||
                    oneOf(named, {"option", "tab", "treeitem"})))
    flags |= PEACH_ACCESSIBILITY_ACTIVATE;
  r.flags = flags;

  if (tag == "label") {
    if (const auto target = facts.attribute("for")) {
      r.labelFor = *target;
      r.hasLabelFor = true;
    }
  }
  r.liveOff = live == "off";
  r.booleans = {disabled, selected, requiredState, invalid, readOnly, multiselectable, atomic, busy};

  // elementAccessibility's test for an element that exposes nothing
  const bool ariaState = r.states || ariaRequired || invalid || ariaReadOnly ||
      ariaMultiselectable || r.hasLevel || r.hasSetSize || r.hasPosition;
  if (!flags && !r.hasSemanticRole && !r.htmlLabel && !container && r.identifier.empty() &&
      r.language.empty() && r.label.empty() && r.hint.empty() && r.value.empty() && !r.range &&
      std::ranges::all_of(r.related, [](const auto& list) { return list.empty(); }) &&
      !ariaState && !disabled && !busy && !atomic && !r.hasRelevant && !r.liveOff)
    return {};
  return encode(r);
}

}  // namespace peach_core_impl
#pragma clang attribute pop
