#pragma once

// what an HTML element's own facts decide about its focus, its interaction
// target and the React handlers its DOM route reaches, derived by the core
// from the element record (css-records.ts) so the host config sends the
// element once and derives nothing per commit

#include "../peach_core_focus.h"
#include <cstdint>
#include <initializer_list>
#include <optional>
#include <string_view>
#include <vector>

namespace peach_core_impl {

// css-records.ts LISTEN: the React handlers on an element, a bit per routed
// DOM type (peach_dom_event) for capture and bubble, and the other handlers
// the core reads
constexpr uint32_t kListenKeys = 1, kListenScroll = 2;
struct DomReactListen {
  uint32_t capture = 0, bubble = 0, other = 0;
  bool operator==(const DomReactListen&) const = default;
};

// css-records.ts STATE: focus flags the host owns, for an open or closed
// dialog or popover and for key listeners added through the element, and the
// accessibility facts only the host knows (element_accessibility.h)
using DomHostFocus = uint32_t;

// the lowercase HTML attributes the derivations read, indexed by DomAttribute
inline constexpr std::string_view kDomAttributeNames[] = {
    "alt", "aria-activedescendant", "aria-atomic", "aria-busy", "aria-checked", "aria-colcount",
    "aria-colindex", "aria-controls", "aria-current", "aria-describedby", "aria-description", "aria-disabled",
    "aria-errormessage", "aria-expanded", "aria-haspopup", "aria-hidden", "aria-invalid", "aria-label",
    "aria-labelledby", "aria-level", "aria-live", "aria-modal", "aria-multiselectable", "aria-orientation",
    "aria-owns", "aria-posinset", "aria-pressed", "aria-readonly", "aria-relevant", "aria-required",
    "aria-rowcount", "aria-rowindex", "aria-selected", "aria-setsize", "aria-valuemax", "aria-valuemin",
    "aria-valuenow", "aria-valuetext", "contenteditable",
    "data-one-id", "data-one-ignore", "data-testid", "defaultvalue", "disabled",
    "for", "hidden", "href", "id", "inert", "lang",
    "list", "max", "min", "multiple", "readonly", "required",
    "role", "selected", "size", "tabindex", "type", "value"};

struct DomAttribute {
  template <size_t length>
  consteval DomAttribute(const char (&name)[length]) : index(0) {
    while (kDomAttributeNames[index] != std::string_view(name, length - 1)) ++index;
  }
  size_t index;
};

class DomElementFacts {
 public:
  std::string_view tag;
  std::optional<std::string_view> attribute(DomAttribute name) const {
    if (!hasAttribute(name)) return std::nullopt;
    return attributeValue(name);
  }
  bool hasAttribute(DomAttribute name) const { return (present_ & (uint64_t{1} << name.index)) != 0; }
  bool hasAnyAttributes(uint64_t mask) const { return (present_ & mask) != 0; }
  uint64_t presentAttributes() const { return present_; }
  // whether an HTML ancestor has one of the tags
  virtual bool withinAncestor(std::initializer_list<std::string_view> tags) const = 0;
  DomReactListen listen;
  DomHostFocus hostFocus = 0;
  // a checkbox or radio's live checkedness, which its attributes only seed
  bool checked = false;
  // the routed types the element's own listeners handle (route.h)
  uint32_t ownListen = 0;
  // the surface's peach_dom_capability flags
  uint32_t capabilities = 0;
  // appearance: none, so a checkbox or radio has no native control to take its taps and carry its role
  bool drawsOwnControl = false;

 protected:
  virtual std::string_view attributeValue(DomAttribute name) const = 0;
  ~DomElementFacts() = default;
  uint64_t present_ = 0;
};

struct DomElementState {
  peach_focus_record focus{};
  // peach_txn_set_interaction's flags and id
  uint32_t interactionFlags = 0;
  std::string_view interactionId;
  // the React half of the node's DOM route record
  DomReactListen listen;
  // the core's own tap and long press, as a browser turns a tap into a click
  // and a held touch into a contextmenu
  bool tap = false, hold = false;
  // the system control drawn here turns its own tap into the click, so nothing around it taps
  bool ownsTap = false;
  // peach_txn_set_accessibility's record, empty when the element exposes nothing
  std::vector<uint8_t> accessibility;
};

DomElementState domElementState(const DomElementFacts&);

}  // namespace peach_core_impl
