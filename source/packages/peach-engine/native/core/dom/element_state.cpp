#include "element_state.h"

#include "element_accessibility.h"
#include "../peach_core_accessibility.h"
#include "../peach_core_css.h"
#include "../peach_core_dom_route.h"

#include <algorithm>
#include <climits>

namespace peach_core_impl {
namespace {

bool oneOf(std::string_view value, std::initializer_list<std::string_view> options) {
  for (const auto option : options)
    if (value == option) return true;
  return false;
}

char lower(char c) { return c >= 'A' && c <= 'Z' ? char(c - 'A' + 'a') : c; }

bool equalsLower(std::string_view value, std::string_view lowercase) {
  if (value.size() != lowercase.size()) return false;
  for (size_t at = 0; at < value.size(); ++at)
    if (lower(value[at]) != lowercase[at]) return false;
  return true;
}

bool oneOfLower(std::string_view value, std::initializer_list<std::string_view> options) {
  for (const auto option : options)
    if (equalsLower(value, option)) return true;
  return false;
}

bool isSpace(char c) { return c == ' ' || (c >= '\t' && c <= '\r'); }

// Number.parseInt(text, 10) as the host config read tabindex, 0 when not finite
int32_t parseTabIndex(std::string_view text) {
  size_t at = 0;
  while (at < text.size() && isSpace(text[at])) ++at;
  bool negative = false;
  if (at < text.size() && (text[at] == '+' || text[at] == '-')) negative = text[at++] == '-';
  int64_t value = 0;
  size_t digits = 0;
  for (; at < text.size() && text[at] >= '0' && text[at] <= '9'; ++at, ++digits)
    value = value <= INT32_MAX ? value * 10 + (text[at] - '0') : value;
  if (!digits) return 0;
  if (negative) value = -value;
  return int32_t(value > INT32_MAX ? INT32_MAX : value < INT32_MIN ? INT32_MIN : value);
}

// a role whose element a phone tap activates without taking focus
bool controlRole(const std::optional<std::string_view>& roles) {
  for (size_t at = 0; roles && at < roles->size();) {
    while (at < roles->size() && isSpace((*roles)[at])) ++at;
    size_t end = at;
    while (end < roles->size() && !isSpace((*roles)[end])) ++end;
    if (end > at && oneOfLower(roles->substr(at, end - at),
              {"button", "link", "menuitem", "menuitemcheckbox", "menuitemradio", "tab", "switch",
               "checkbox", "radio", "option", "slider"}))
      return true;
    at = end;
  }
  return false;
}

// react writes true as an empty attribute
bool editable(const std::optional<std::string_view>& value) {
  return value && (value->empty() || equalsLower(*value, "true") ||
                   equalsLower(*value, "plaintext-only"));
}

}  // namespace

DomElementState domElementState(const DomElementFacts& facts) {
  DomElementState state;
  const auto tag = facts.tag;
  const auto type = facts.attribute("type");
  const auto href = facts.attribute("href");
  const auto tabIndex = facts.attribute("tabindex");
  const auto contentEditable = facts.attribute("contenteditable");
  const bool link = tag == "a" && href && !href->empty();

  // a focusable area, before the core checks it is shown, enabled, live and
  // outside inert content
  const bool focusable = !(tag == "input" && type && equalsLower(*type, "hidden")) &&
      (tabIndex || oneOf(tag, {"button", "input", "select", "textarea", "summary"}) || link ||
       editable(contentEditable));
  uint32_t flags = focusable ? PEACH_FOCUS_FOCUSABLE : 0;
  if (facts.hasAttribute("inert") || facts.hasAttribute("hidden")) flags |= PEACH_FOCUS_INERT;
  // an element taking typed input shows focus whatever the modality
  if (tag == "textarea" ||
      (tag == "input" && !oneOfLower(type.value_or("text"), {"checkbox", "radio", "button", "submit",
                                                             "reset", "image", "file", "color",
                                                             "range", "hidden"})) ||
      (tag != "input" && editable(contentEditable)))
    flags |= PEACH_FOCUS_TYPED;
  if (facts.listen.other & kListenKeys) flags |= PEACH_FOCUS_KEYS;
  // as chrome activates them: enter clicks on press, space on release
  if (tag == "button" || tag == "summary" || link) flags |= PEACH_FOCUS_ACTIVATE_ENTER;
  if (tag == "button" || tag == "summary" ||
      (tag == "input" && type &&
       (equalsLower(*type, "checkbox") || equalsLower(*type, "radio") ||
        equalsLower(*type, "button") || equalsLower(*type, "submit") ||
        equalsLower(*type, "reset"))))
    flags |= PEACH_FOCUS_ACTIVATE_SPACE;
  // a control keeps focus where it is when a phone tap lands on it, disabled or
  // not; elements a click listener makes pressable keep it through their tap
  if (!(flags & PEACH_FOCUS_TYPED) &&
      (oneOf(tag, {"button", "label", "select", "summary", "input"}) || link ||
       (facts.hostFocus & kHostNativeControl) || controlRole(facts.attribute("role"))))
    flags |= PEACH_FOCUS_PRESS_KEEPS;
  state.focus = {flags | (facts.hostFocus & kHostFocusMask), focusable && tabIndex ? parseTabIndex(*tabIndex) : 0};

  if (const auto id = facts.attribute("data-one-id")) state.interactionId = *id;
  if (const auto ignore = facts.attribute("data-one-ignore"); ignore && *ignore != "false")
    state.interactionFlags = PEACH_INTERACTION_IGNORE;
  state.listen = facts.listen;
  // a form input standing in for a custom control, hidden from the user
  const bool proxy = tag == "input" && facts.attribute("aria-hidden") == "true" && tabIndex &&
      parseTabIndex(*tabIndex) < 0;
  const auto input = type ? *type : std::string_view("text");
  const bool tap = oneOf(tag, {"button", "label", "summary"}) ||
      (link && (facts.capabilities & PEACH_DOM_OPENS_LINKS)) ||
      (tag == "input" && (equalsLower(input, "submit") || equalsLower(input, "reset") ||
                          equalsLower(input, "image") || equalsLower(input, "radio") ||
                          equalsLower(input, "checkbox")));
  const uint32_t heard = facts.listen.capture | facts.listen.bubble | facts.ownListen;
  constexpr uint32_t mouse = ((1u << (PEACH_DOM_MOUSELEAVE + 1)) - 1) & ~((1u << PEACH_DOM_MOUSEDOWN) - 1);
  state.ownsTap = !proxy && tag == "input" && equalsLower(input, "checkbox") &&
      !facts.drawsOwnControl && (facts.capabilities & PEACH_DOM_NATIVE_CHECKBOX);
  state.tap = !facts.hasAttribute("disabled") && !proxy && !state.ownsTap &&
      (tap || (heard & (mouse | 1u << PEACH_DOM_CLICK)));
  state.hold = heard & 1u << PEACH_DOM_CONTEXTMENU;
  state.accessibility = domElementAccessibility(facts, state.tap);
  return state;
}

}  // namespace peach_core_impl
