#include "focus.h"
#include "../style/peach_core_closure_fields.h"
#include "../style/visual_style.h"
#include "../utf.h"
#include "../../scene_table.h"
#include "../input/gesture_arena.h"
#include <algorithm>
#include <climits>
#include <cmath>
#include <cstring>
#include <string_view>

using namespace peach_core_impl;
using peach_scene::kFirstChild;
using peach_scene::kNextSibling;
using peach_scene::kParent;

namespace {

int parentOf(const DomTree& tree, int slot) { return tree.parent(slot); }

bool displayNone(const DomTree& tree, int slot) {
  const auto& layout = tree.authoredLayout(slot);
  return layout.unit[peach_core_style::k_display] &&
         layout.value[peach_core_style::k_display] == PEACH_ENUM_display_none;
}

int topModal(const FocusHost& host) {
  const auto& layers = host.focus.layers;
  for (auto layer = layers.rbegin(); layer != layers.rend(); ++layer)
    if (layer->modal) return layer->slot;
  return -1;
}

// focus() reaches it: a focusable area under the surface, shown, enabled, and
// neither inert nor outside the topmost modal
bool focusable(FocusHost& host, int slot) {
  if (slot < 0 || !host.live(slot) || !(host.focusFlags(slot) & PEACH_FOCUS_FOCUSABLE) ||
      host.disabled(slot) || peach_style_store::visualVisibility(slot) != PEACH_ENUM_visibility_visible)
    return false;
  const int container = host.container();
  const int modal = topModal(host);
  bool inModal = modal < 0;
  for (int at = slot; at >= 0; at = parentOf(host, at)) {
    if (at == modal) inModal = true;
    if (at == container) return inModal;
    if (displayNone(host, at) || (host.focusFlags(at) & PEACH_FOCUS_INERT)) return false;
  }
  return false;
}

void notify(FocusHost& host, const peach_focus_change& change) {
  auto& focus = host.focus;
  if (!focus.client.focus) return;
  if (focus.delivering) {
    focus.pending.push_back(change);
    return;
  }
  focus.delivering = true;
  focus.client.focus(focus.client.user, &change);
  for (size_t at = 0; at < focus.pending.size() && at < 1024; ++at) {
    const auto next = focus.pending[at];
    focus.client.focus(focus.client.user, &next);
  }
  focus.pending.clear();
  focus.delivering = false;
}

void showFocus(FocusHost& host) { host.showFocus(host.focus.slot, host.focus.visible); }

bool attached(const DomTree& tree, int slot) {
  const int container = tree.container();
  for (int at = slot; at >= 0 && tree.live(at); at = parentOf(tree, at))
    if (at == container) return true;
  return false;
}

int previousSibling(const DomTree& tree, int slot) {
  const int parent = parentOf(tree, slot);
  if (parent < 0) return -1;
  int previous = -1;
  for (int child = tree.firstChild(parent); child >= 0 && child != slot;
       child = tree.nextSibling(child))
    previous = child;
  return previous;
}

void setStart(FocusHost& host, int slot, Focus::StartMode mode) {
  auto& start = host.focus.start;
  start.path.clear();
  if (slot < 0) {
    start.node = 0;
    return;
  }
  start.node = host.handle(slot);
  start.mode = mode;
  start.revision = host.topologyRevision();
  const int container = host.container();
  for (int at = slot; at >= 0; at = at == container ? -1 : parentOf(host, at)) {
    const int previous = at == container ? -1 : previousSibling(host, at);
    start.path.push_back({host.handle(at), previous >= 0 ? host.handle(previous) : 0});
  }
}

// a starting point that left the tree becomes the position its topmost
// removed ancestor left, as a collapsed range does: after the sibling before
// it, else inside its parent
void settleStart(FocusHost& host) {
  auto& start = host.focus.start;
  if (!start.node) return;
  const int slot = host.resolve(start.node);
  if (slot >= 0 && attached(host, slot)) {
    if (start.revision != host.topologyRevision()) setStart(host, slot, start.mode);
    return;
  }
  const auto& path = start.path;
  size_t removed = 0;
  while (removed + 1 < path.size()) {
    const int parent = host.resolve(path[removed + 1].first);
    if (parent >= 0 && attached(host, parent)) break;
    ++removed;
  }
  if (removed + 1 >= path.size()) {
    setStart(host, -1, Focus::StartMode::node);
    return;
  }
  const int parent = host.resolve(path[removed + 1].first);
  const int previous = host.resolve(path[removed].second);
  if (previous >= 0 && attached(host, previous) && parentOf(host, previous) == parent)
    setStart(host, previous, Focus::StartMode::afterSubtree);
  else
    setStart(host, parent, Focus::StartMode::beforeChildren);
}

// moves focus to slot (-1 blurs). origin decides :focus-visible; any origin
// but a script reaches the client
peach_focus_change move(FocusHost& host, int slot, peach_focus_origin origin, bool fromScript) {
  auto& focus = host.focus;
  const int previous = focus.slot >= 0 && host.live(focus.slot) ? focus.slot : -1;
  const uint32_t flags = slot >= 0 ? host.focusFlags(slot) : 0;
  const bool typed = flags & PEACH_FOCUS_TYPED;
  const bool visible = slot >= 0 && (origin == PEACH_FOCUS_ORIGIN_KEYBOARD || typed ||
                                     (origin == PEACH_FOCUS_ORIGIN_SCRIPT && focus.keyboard));
  peach_focus_change change{focus.handle, slot >= 0 ? host.handle(slot) : 0, visible};
  if (slot == focus.slot && change.next == focus.handle) {
    change.previous = change.next;
    if (visible && !focus.visible) {
      focus.visible = true;
      showFocus(host);
    }
    change.visible = focus.visible;
    return change;
  }
  focus.slot = slot;
  focus.handle = change.next;
  if (slot >= 0) setStart(host, slot, Focus::StartMode::node);
  focus.visible = visible;
  focus.spaceTarget = 0;
  showFocus(host);
  // android's core controls need revealing too; native fields scroll through their host.
  const auto personality = host.device().personality;
  if (slot >= 0 && origin != PEACH_FOCUS_ORIGIN_POINTER && origin != PEACH_FOCUS_ORIGIN_NATIVE &&
      (personality == PEACH_PERSONALITY_NONE ||
       (personality == PEACH_PERSONALITY_ANDROID && !(flags & PEACH_FOCUS_NATIVE))) &&
      !host.inTransaction())
    host.reveal(slot);
  if (focus.settled) focus.settled(host);
  if (focus.native && origin != PEACH_FOCUS_ORIGIN_NATIVE) {
    if (previous >= 0 && (host.focusFlags(previous) & PEACH_FOCUS_NATIVE))
      focus.native(focus.nativeUser, change.previous, 0);
    if (flags & PEACH_FOCUS_NATIVE) focus.native(focus.nativeUser, change.next, 1);
  }
  if (!fromScript) notify(host, change);
  return change;
}

// the first focusable node under root in tree order
int firstFocusable(FocusHost& host, int root, unsigned depth = 0) {
  if (depth >= 512) return -1;
  for (int child = host.firstChild(root); child >= 0;
       child = host.nextSibling(child)) {
    if (displayNone(host, child) || (host.focusFlags(child) & PEACH_FOCUS_INERT)) continue;
    if (focusable(host, child)) return child;
    if (const int found = firstFocusable(host, child, depth + 1); found >= 0) return found;
  }
  return -1;
}

int scopeRoot(const FocusHost& host) {
  const int modal = topModal(host);
  return modal >= 0 ? modal : host.container();
}

// the dialog focusing steps: the first focusable descendant, else the modal itself
int modalDelegate(FocusHost& host, int modal) {
  const int first = firstFocusable(host, modal);
  return first >= 0 || !focusable(host, modal) ? first : modal;
}

// chromium's ScopedFocusNavigation over one scope: tabbable nodes in tree order
// and where the starting point sits among them
struct Navigation {
  struct Candidate {
    double at;
    int slot;
    int32_t tab;
  };
  std::vector<Candidate> order;
  int start = -1;
  Focus::StartMode mode = Focus::StartMode::node;
  bool found = false;
  double position = 0;
  int counter = 0;

  void visit(FocusHost& host, int slot, bool hidden, unsigned depth = 0) {
    if (depth >= 512) return;
    const double at = counter++;
    const uint32_t flags = host.focusFlags(slot);
    const int32_t tab = host.tabIndex(slot);
    hidden = hidden || displayNone(host, slot) || (flags & PEACH_FOCUS_INERT);
    if (slot == start && mode != Focus::StartMode::afterSubtree) {
      found = true;
      position = mode == Focus::StartMode::node ? at : at + 0.5;
    }
    if (!hidden && (flags & PEACH_FOCUS_FOCUSABLE) && tab >= 0 && !host.disabled(slot) &&
        peach_style_store::visualVisibility(slot) == PEACH_ENUM_visibility_visible)
      order.push_back({at, slot, tab});
    for (int child = host.firstChild(slot); child >= 0;
         child = host.nextSibling(child))
      visit(host, child, hidden, depth + 1);
    if (slot == start && mode == Focus::StartMode::afterSubtree) {
      found = true;
      position = counter - 0.5;
    }
  }

  // NextFocusableElement and PreviousFocusableElement, from the starting point
  // when there is one inside the scope
  int pick(bool current, int32_t tab, bool backward) const {
    if (!backward) {
      if (current) {
        // a node outside the tabbing cycle continues in tree order
        if (tab < 0) {
          for (const auto& c : order)
            if (c.at > position) return c.slot;
          return -1;
        }
        for (const auto& c : order)
          if (c.at > position && c.tab == tab) return c.slot;
        if (!tab) return -1;
      }
      const int32_t above = current ? tab : 0;
      int winner = -1;
      int32_t lowest = INT32_MAX;
      for (const auto& c : order)
        if (c.tab > above && c.tab < lowest) winner = c.slot, lowest = c.tab;
      if (winner >= 0) return winner;
      for (const auto& c : order)
        if (!c.tab) return c.slot;
      return -1;
    }
    if (current && tab < 0) {
      for (auto c = order.rbegin(); c != order.rend(); ++c)
        if (c->at < position) return c->slot;
      return -1;
    }
    for (auto c = order.rbegin(); c != order.rend(); ++c)
      if ((!current || c->at < position) && c->tab == (current ? tab : 0)) return c->slot;
    const int32_t below = current && tab ? tab : INT32_MAX;
    int winner = -1;
    int32_t highest = 0;
    for (auto c = order.rbegin(); c != order.rend(); ++c)
      if (c->tab > highest && c->tab < below) winner = c->slot, highest = c->tab;
    return winner;
  }

  int next(const FocusHost& host, bool backward) const {
    const int32_t tab = start >= 0 && mode == Focus::StartMode::node &&
                                (host.focusFlags(start) & PEACH_FOCUS_FOCUSABLE)
                            ? host.tabIndex(start)
                            : 0;
    const int next = pick(found, tab, backward);
    return next >= 0 || !found ? next : pick(false, 0, backward);
  }
};

// the node Tab reaches from a starting point inside the topmost modal or the
// surface. past either end it wraps, as Chromium does when no browser UI takes focus
int sequential(FocusHost& host, int start, Focus::StartMode mode, bool backward) {
  const int root = scopeRoot(host);
  if (root < 0) return -1;
  Navigation navigation;
  navigation.start = start;
  navigation.mode = mode;
  navigation.visit(host, root, false);
  return navigation.next(host, backward);
}

bool modifier(const peach_key_event& key, uint32_t mask) { return key.modifiers & mask; }

bool keyIs(const peach_key_event& key, std::string_view name) {
  if (!key.key && key.key_len) return false;
  return std::string_view(key.key ? key.key : "", key.key_len) == name;
}

void normalize(std::u16string& value, uint32_t flags) {
  if (flags & PEACH_DOM_TEXT_MULTILINE) {
    for (size_t read = 0, write = 0;;) {
      if (read == value.size()) {
        value.resize(write);
        break;
      }
      char16_t unit = value[read++];
      if (unit == u'\r') {
        unit = u'\n';
        if (read < value.size() && value[read] == u'\n') ++read;
      }
      value[write++] = unit;
    }
  } else {
    std::erase_if(value, [](char16_t unit) { return unit == u'\r' || unit == u'\n'; });
  }
}

bool highSurrogate(char16_t unit) { return unit >= 0xd800 && unit <= 0xdbff; }
bool lowSurrogate(char16_t unit) { return unit >= 0xdc00 && unit <= 0xdfff; }

bool isSpaceUnit(char16_t unit) {
  return unit == u' ' || unit == u'\t' || unit == u'\n' || unit == u'\r' || unit == u'\u00a0';
}

bool isWordUnit(char16_t unit) {
  return (unit >= u'a' && unit <= u'z') || (unit >= u'A' && unit <= u'Z') ||
         (unit >= u'0' && unit <= u'9') || unit == u'_' || unit >= 0x80;
}

uint32_t stepLeft(const std::u16string& value, uint32_t pos) {
  if (!pos) return 0;
  --pos;
  if (pos && lowSurrogate(value[pos]) && highSurrogate(value[pos - 1])) --pos;
  return pos;
}

uint32_t stepRight(const std::u16string& value, uint32_t pos) {
  const auto length = static_cast<uint32_t>(value.size());
  if (pos >= length) return length;
  if (highSurrogate(value[pos]) && pos + 1 < length && lowSurrogate(value[pos + 1])) return pos + 2;
  return pos + 1;
}

uint32_t clampSurrogate(const std::u16string& value, uint32_t pos) {
  const auto length = static_cast<uint32_t>(value.size());
  if (pos >= length) return length;
  if (pos && lowSurrogate(value[pos]) && highSurrogate(value[pos - 1])) return pos - 1;
  return pos;
}

uint32_t stepWord(const std::u16string& value, uint32_t pos, bool forward) {
  const auto length = static_cast<uint32_t>(value.size());
  if (forward) {
    while (pos < length && isSpaceUnit(value[pos])) pos = stepRight(value, pos);
    if (pos >= length) return length;
    const bool word = isWordUnit(value[pos]);
    while (pos < length && !isSpaceUnit(value[pos]) && isWordUnit(value[pos]) == word)
      pos = stepRight(value, pos);
    return pos;
  }
  while (pos > 0 && isSpaceUnit(value[stepLeft(value, pos)])) pos = stepLeft(value, pos);
  if (!pos) return 0;
  const bool word = isWordUnit(value[stepLeft(value, pos)]);
  while (pos > 0) {
    const uint32_t prev = stepLeft(value, pos);
    if (isSpaceUnit(value[prev]) || isWordUnit(value[prev]) != word) break;
    pos = prev;
  }
  return pos;
}

uint32_t lineStart(const std::u16string& value, uint32_t pos) {
  while (pos > 0 && value[pos - 1] != u'\n') --pos;
  return pos;
}

uint32_t lineEnd(const std::u16string& value, uint32_t pos) {
  const auto length = static_cast<uint32_t>(value.size());
  while (pos < length && value[pos] != u'\n') ++pos;
  return pos;
}

void select(FocusHost& host, peach_node node, DOMText& field, uint32_t start, uint32_t end,
            uint32_t direction) {
  if (field.start == start && field.end == end && field.direction == direction) return;
  field.start = start;
  field.end = end;
  field.direction = direction;
  host.emit({PEACH_EVENT_TEXT_SELECT, host.surface(), node, host.time()});
}

bool edit(FocusHost& host, peach_node node, uint32_t start, uint32_t end, peach_dom_edit_kind kind,
          std::u16string text, bool native = false) {
  auto found = host.fields.find(host.resolve(node));
  if (found == host.fields.end() || (found->second.flags & PEACH_DOM_TEXT_DISABLED)) return false;
  const auto& field = found->second;
  const auto length = static_cast<uint32_t>(field.value.size());
  end = std::min(end, length);
  start = std::min(start, end);
  const bool composing = kind == PEACH_DOM_EDIT_COMPOSITION;
  const bool hasData = kind == PEACH_DOM_EDIT_INSERT || kind == PEACH_DOM_EDIT_PASTE || composing;
  const bool inserting = hasData || kind == PEACH_DOM_EDIT_NEWLINE;
  if (kind == PEACH_DOM_EDIT_NEWLINE) text = u"\n";
  const bool needsNormalization =
      native && (text.find(u'\r') != std::u16string::npos ||
                 (!(field.flags & PEACH_DOM_TEXT_MULTILINE) && text.find(u'\n') != std::u16string::npos));
  normalize(text, field.flags);
  const auto prior = field.value;
  const auto notifyText = [&](bool before) {
    const auto& client = host.focus.client;
    if (!client.text) return false;
    const std::vector<uint16_t> data(text.begin(), text.end());
    return client.text(client.user, node, before, kind, hasData ? data.data() : nullptr,
                       hasData ? data.size() : 0) != 0;
  };
  if ((!inserting || composing) && (field.flags & PEACH_DOM_TEXT_READ_ONLY)) return false;
  if (notifyText(true)) return false;
  found = host.fields.find(host.resolve(node));
  if (found == host.fields.end() || found->second.value != prior ||
      (found->second.flags & (PEACH_DOM_TEXT_DISABLED | PEACH_DOM_TEXT_READ_ONLY)))
    return false;
  if (composing) return true;
  auto& current = found->second;
  const uint32_t remaining = length - (end - start);
  const uint32_t capacity = current.maxLength > remaining ? current.maxLength - remaining : 0;
  if (native && !needsNormalization && text.size() <= capacity)
    return (inserting && !text.empty()) || (!inserting && start != end);
  if (text.size() > capacity) {
    const auto cut = capacity && highSurrogate(text[capacity - 1]) && lowSurrogate(text[capacity])
                         ? capacity - 1
                         : capacity;
    text.resize(cut);
  }
  if ((inserting && text.empty()) || (!inserting && start == end)) return false;
  current.history.willReplace(current.value, start, end, text, current.start != current.end,
                              kind == PEACH_DOM_EDIT_PASTE);
  current.value.replace(start, end - start, text);
  current.start = current.end = start + static_cast<uint32_t>(text.size());
  current.direction = 0;
  host.fieldContentChanged(host.resolve(node));
  notifyText(false);
  return !native;
}

}  // namespace

void peach_core_impl::focusApply(FocusHost& host, int slot, uint32_t flags, int32_t tabIndex) {
  constexpr uint32_t layered = PEACH_FOCUS_MODAL | PEACH_FOCUS_CLOSABLE;
  const uint32_t was = host.focusFlags(slot);
  const bool wasLayer = was & layered;
  const bool wasClosable = was & PEACH_FOCUS_CLOSABLE;
  host.storeFocus(slot, flags, tabIndex);
  auto& layers = host.focus.layers;
  if (!wasLayer && (flags & layered)) {
    const bool modal = flags & PEACH_FOCUS_MODAL;
    // an auto popover opened over another open one restores nothing, as in Chromium
    const bool nested = !modal && std::ranges::any_of(layers, [](const Layer& layer) {
      return !layer.modal && !layer.closed;
    });
    layers.push_back({slot, host.handle(slot), nested ? PEACH_NODE_NONE : host.focus.handle, modal});
  } else if (wasLayer) {
    for (auto& layer : layers)
      if (layer.slot == slot && !layer.closed) {
        if (flags & layered) layer.modal = flags & PEACH_FOCUS_MODAL;
        else layer.closed = true;
      }
  }
  auto& closers = host.focus.closers;
  const peach_node handle = host.handle(slot);
  if (!wasClosable && (flags & PEACH_FOCUS_CLOSABLE)) closers.push_back(handle);
  else if (wasClosable && !(flags & PEACH_FOCUS_CLOSABLE)) std::erase(closers, handle);
}

void peach_core_impl::focusRetire(FocusHost& host, int slot) {
  if (host.focusFlags(slot) & PEACH_FOCUS_CLOSABLE) std::erase(host.focus.closers, host.handle(slot));
  for (auto& layer : host.focus.layers)
    if (layer.slot == slot) layer.closed = true;
  host.fields.erase(slot);
}

void peach_core_impl::focusCommitted(FocusHost& host) {
  auto& focus = host.focus;
  // layers that closed restore the focus they found when they opened: a
  // dialog when focus was inside it or nowhere, a popover only from inside
  for (size_t at = focus.layers.size(); at-- > 0;) {
    const auto layer = focus.layers[at];
    if (!layer.closed) continue;
    focus.layers.erase(focus.layers.begin() + at);
    bool inside = layer.modal && focus.slot < 0;
    for (int up = focus.slot; up >= 0 && !inside; up = parentOf(host, up)) inside = up == layer.slot;
    if (!inside) continue;
    const int restore = host.resolve(layer.restore);
    if (restore >= 0 && focusable(host, restore)) move(host, restore, PEACH_FOCUS_ORIGIN_SCRIPT, false);
  }
  // a modal that opened focuses its delegate
  for (size_t at = 0; at < focus.layers.size(); ++at) {
    if (focus.layers[at].opened) continue;
    focus.layers[at].opened = true;
    const bool modal = focus.layers[at].modal;
    const int layerSlot = focus.layers[at].slot;
    if (modal && layerSlot == topModal(host))
      move(host, modalDelegate(host, layerSlot), PEACH_FOCUS_ORIGIN_SCRIPT, false);
  }
  settleStart(host);
  // the focus fixup rule: a focused node that left, hid or went inert loses focus
  if (focus.handle && !focusable(host, host.resolve(focus.handle)))
    move(host, -1, PEACH_FOCUS_ORIGIN_SCRIPT, false);
}

static peach_focus_change focusPressDefault(FocusHost& host, int hit) {
  host.focus.pressed = hit >= 0 ? host.handle(hit) : 0;
  if (hit >= 0) setStart(host, hit, Focus::StartMode::node);
  int target = hit;
  while (target >= 0 && !focusable(host, target)) target = parentOf(host, target);
  return move(host, target, PEACH_FOCUS_ORIGIN_POINTER, false);
}

// hands a press's focus default to the client, which settles it after the
// handlers that can prevent it: on the down's own touch when an observer
// receives one, else on an event of its own. a phone tap's goes ahead of the
// lift's other events, as the tap's mousedown precedes its click
static void queuePress(FocusHost& host, int hit, uint32_t pointer, std::vector<peach_event>& events,
                       size_t queued, bool tap) {
  auto& focus = host.focus;
  if (!focus.client.focus) {
    focusPressDefault(host, hit);
    return;
  }
  if (++focus.nextPress == 0) ++focus.nextPress;
  focus.pendingPresses.emplace(focus.nextPress, hit >= 0 ? host.handle(hit) : 0);
  for (size_t at = queued; at < events.size() && !tap; ++at) {
    auto& event = events[at];
    if (event.type != PEACH_EVENT_TOUCH || event.surface != host.surface() ||
        event.data.touch.phase != PEACH_TOUCH_BEGAN || event.data.touch.pointer != pointer)
      continue;
    event.data.touch.focus_press = focus.nextPress;
    return;
  }
  peach_event event{PEACH_EVENT_TOUCH, host.surface(), 0, host.time()};
  event.data.touch.pointer = pointer;
  event.data.touch.focus_press = focus.nextPress;
  const size_t size = events.size();
  host.emit(event);
  if (tap && events.size() > size)
    std::rotate(events.begin() + std::ptrdiff_t(queued), events.end() - 1, events.end());
}

void peach_core_impl::focusPointers(FocusHost& host, peach_pointer_phase phase,
                                    std::span<const peach_pointer_point> points, int hit,
                                    bool stoppedScroll, double timeMs,
                                    std::vector<peach_event>& events, size_t queued) {
  auto& focus = host.focus;
  auto& tap = focus.tap;
  const auto personality = host.device().personality;
  const auto moved = std::ranges::find(points, 0u, &peach_pointer_point::stationary);
  if (phase == PEACH_POINTER_DOWN) {
    if (moved == points.end()) return;
    focus.keyboard = false;
    if (personality == PEACH_PERSONALITY_NONE) {
      queuePress(host, hit, moved->pointer, events, queued, false);
      return;
    }
    if (focus.visible && focus.slot >= 0 && !(host.focusFlags(focus.slot) & PEACH_FOCUS_TYPED)) {
      focus.visible = false;
      showFocus(host);
    }
    // a control never takes first responder, so the keyboard stays and its click lands.
    // the walk stops below the root, where document and window listeners hang and make
    // it pressable without making the page a control
    bool keeps = false;
    for (int at = hit; at >= 0 && at != host.root(); at = parentOf(host, at)) {
      const uint32_t flags = host.focusFlags(at);
      if (flags & PEACH_FOCUS_TYPED) break;
      if ((flags & PEACH_FOCUS_PRESS_KEEPS) || host.pressable(at)) {
        keeps = true;
        break;
      }
    }
    // a second finger makes the touch a gesture
    tap = {moved->pointer, hit >= 0 ? host.handle(hit) : 0, moved->x, moved->y, timeMs,
           !tap.live && points.size() == 1 && !stoppedScroll && !keeps};
    return;
  }
  if (!tap.live) return;
  if (points.empty() && phase == PEACH_POINTER_CANCEL) tap.live = false;
  for (const auto& point : points) {
    if (point.stationary || point.pointer != tap.pointer) continue;
    // a drag past the slop, a hold or a cancel is no tap, and moves no focus
    if (phase == PEACH_POINTER_CANCEL ||
        std::hypot(point.x - tap.x, point.y - tap.y) >
            peach::input::gesture::touchSlop(personality == PEACH_PERSONALITY_ANDROID) ||
        timeMs - tap.timeMs > peach::input::gesture::kTapMaxDurationMs)
      tap.live = false;
    else if (phase == PEACH_POINTER_UP) {
      tap.live = false;
      const int target = tap.hit ? host.resolve(tap.hit) : -1;
      if (!tap.hit || (target >= 0 && host.live(target)))
        queuePress(host, target, tap.pointer, events, queued, true);
    }
  }
}

peach_focus_change peach_core_impl::focusSet(FocusHost& host, int slot, peach_focus_origin origin) {
  if (slot >= 0 && !focusable(host, slot))
    return {host.focus.handle, host.focus.handle, host.focus.visible};
  return move(host, slot, origin, origin == PEACH_FOCUS_ORIGIN_SCRIPT);
}

peach_status peach_core_impl::focusRequest(FocusHost& host, peach_node node,
    peach_focus_origin origin, peach_focus_change* out) {
  if (origin < PEACH_FOCUS_ORIGIN_SCRIPT || origin > PEACH_FOCUS_ORIGIN_PRESS_CANCEL)
    return PEACH_E_INVALID;
  if (origin >= PEACH_FOCUS_ORIGIN_PRESS_DEFAULT) {
    if (node > UINT32_MAX) return PEACH_E_INVALID;
    auto& focus = host.focus;
    const auto pending = focus.pendingPresses.extract(uint32_t(node));
    peach_focus_change change{focus.handle, focus.handle, focus.visible};
    if (!pending.empty() && origin == PEACH_FOCUS_ORIGIN_PRESS_DEFAULT) {
      const auto target = pending.mapped();
      const int hit = target ? host.resolve(target) : -1;
      if (!target || (hit >= 0 && host.live(hit))) change = focusPressDefault(host, hit);
    }
    if (out) *out = change;
    return PEACH_OK;
  }
  const int slot = node ? host.resolve(node) : -1;
  if (node && slot < 0) return PEACH_E_STALE_HANDLE;
  const auto change = focusSet(host, slot, origin);
  if (out) *out = change;
  return PEACH_OK;
}

std::array<peach_node, 2> peach_core_impl::focusTabNeighbors(
    FocusHost& host, const std::function<bool(peach_node)>& accept) {
  if (host.focus.slot < 0) return {};
  const int root = scopeRoot(host);
  if (root < 0) return {};
  Navigation navigation;
  navigation.start = host.focus.slot;
  navigation.visit(host, root, false);
  std::erase_if(navigation.order, [&](const auto& c) {
    return c.slot == navigation.start || !accept(host.handle(c.slot));
  });
  const auto neighbor = [&](bool backward) {
    const int slot = navigation.next(host, backward);
    return slot < 0 ? PEACH_NODE_NONE : host.handle(slot);
  };
  return {neighbor(true), neighbor(false)};
}

bool peach_core_impl::focusTabbable(FocusHost& host, int slot) {
  return focusable(host, slot) && host.tabIndex(slot) >= 0;
}

bool peach_core_impl::inputCloseRequest(FocusHost& host) {
  auto& focus = host.focus;
  if (focus.closers.empty()) return false;
  if (focus.client.close) focus.client.close(focus.client.user, focus.closers.back());
  return true;
}

void peach_core_impl::inputKey(FocusHost& host, const peach_key_event& key, uint32_t* handled) {
  if (!handled) return;
  *handled = 0;
  auto& focus = host.focus;
  const bool down = key.phase == PEACH_KEY_DOWN;
  const bool command = modifier(key, PEACH_KEY_CONTROL | PEACH_KEY_ALT | PEACH_KEY_META);
  if (down && !command) {
    focus.keyboard = true;
    if (focus.slot >= 0 && !focus.visible) {
      focus.visible = true;
      showFocus(host);
    }
  }
  const int focused = focus.slot >= 0 && host.live(focus.slot) ? focus.slot : -1;
  const int target = focused >= 0 ? focused : host.root();
  if (target < 0) return;
  bool listened = false;
  for (int at = target; at >= 0 && !listened; at = parentOf(host, at))
    listened = host.focusFlags(at) & PEACH_FOCUS_KEYS;
  if (listened && focus.client.key && focus.client.key(focus.client.user, host.handle(target), &key)) {
    *handled = 1;
    return;
  }
  if (key.composing) return;
  // the client's handler may have moved focus
  const int current = focus.slot >= 0 && host.live(focus.slot) ? focus.slot : -1;
  const uint32_t flags = current >= 0 ? host.focusFlags(current) : 0;
  if (!down) {
    if (keyIs(key, " ") && focus.spaceTarget && focus.spaceTarget == focus.handle) {
      focus.spaceTarget = 0;
      if (focus.client.activate) focus.client.activate(focus.client.user, focus.handle);
      *handled = 1;
    }
    return;
  }
  if (keyIs(key, "Escape") && !command && !focus.closers.empty()) {
    *handled = inputCloseRequest(host);
    return;
  }
  const uint32_t copyModifier =
#if defined(__APPLE__)
      PEACH_KEY_META;
#else
      PEACH_KEY_CONTROL;
#endif
  if (!(flags & PEACH_FOCUS_TYPED) &&
      (key.modifiers & (PEACH_KEY_SHIFT | PEACH_KEY_CONTROL | PEACH_KEY_ALT | PEACH_KEY_META)) ==
          copyModifier &&
      (key.code || !key.code_len) &&
      std::string_view(key.code ? key.code : "", key.code_len) == "KeyC" && host.copySelection()) {
    *handled = 1;
    return;
  }
  if (!command && !(flags & PEACH_FOCUS_TYPED) && host.selectionKey(key)) {
    *handled = 1;
    return;
  }
  const auto personality = host.device().personality;
  // UIKit owns hardware focus. Android's mounted DOM controls use the core's tab order.
  if (keyIs(key, "Tab") && !command && personality != PEACH_PERSONALITY_IOS) {
    settleStart(host);
    const int next = sequential(host, host.resolve(focus.start.node), focus.start.mode,
                                modifier(key, PEACH_KEY_SHIFT));
    if (next < 0) return;
    move(host, next, PEACH_FOCUS_ORIGIN_KEYBOARD, false);
    *handled = 1;
    return;
  }
  // as chrome activates them: enter clicks on press, space on release
  const auto field = host.fields.find(current);
  const bool submit =
      !command && field != host.fields.end() && !(field->second.flags & PEACH_DOM_TEXT_MULTILINE);
  if (keyIs(key, "Enter") && ((flags & PEACH_FOCUS_ACTIVATE_ENTER) || submit)) {
    if (focus.client.activate) focus.client.activate(focus.client.user, focus.handle);
    *handled = 1;
    return;
  }
  if (keyIs(key, " ") && (flags & PEACH_FOCUS_ACTIVATE_SPACE)) {
    if (!key.repeat) focus.spaceTarget = focus.handle;
    *handled = 1;
    return;
  }
  if (!modifier(key, PEACH_KEY_HOST_TEXT) && !host.hostScroll() &&
      domTextKey(host, current, key)) {
    *handled = 1;
    return;
  }
  // a field keeps its editing keys, and UIKit scrolls through its focus system
  if ((flags & PEACH_FOCUS_TYPED) || command || personality == PEACH_PERSONALITY_IOS) return;
  const bool shift = modifier(key, PEACH_KEY_SHIFT);
  struct Scroll {
    std::string_view key;
    int axis;
    ScrollStep step;
    double sign;
    bool shifted;
  };
  static constexpr Scroll scrolls[] = {
      {"ArrowDown", 1, ScrollStep::line, 1, false},  {"ArrowUp", 1, ScrollStep::line, -1, false},
      {"ArrowRight", 0, ScrollStep::line, 1, false}, {"ArrowLeft", 0, ScrollStep::line, -1, false},
      {"PageDown", 1, ScrollStep::page, 1, false},   {"PageUp", 1, ScrollStep::page, -1, false},
      {" ", 1, ScrollStep::page, 1, false},          {" ", 1, ScrollStep::page, -1, true},
      {"End", 1, ScrollStep::document, 1, false},    {"Home", 1, ScrollStep::document, -1, false},
  };
  for (const auto& scroll : scrolls) {
    if (!keyIs(key, scroll.key) || shift != scroll.shifted) continue;
    const int pressed = host.resolve(focus.pressed);
    const int from = current >= 0 ? current
                     : pressed >= 0 && host.live(pressed) ? pressed
                                                          : host.root();
    if (from >= 0 && host.keyScroll(from, scroll.axis, scroll.step, scroll.sign)) *handled = 1;
    break;
  }
}

size_t peach_core_impl::domText(FocusHost& host, int slot, peach_dom_text_command command,
                                const uint8_t* request, size_t requestSize, uint8_t* reply,
                                size_t replySize) {
  const peach_node node = host.handle(slot);
  if (command == PEACH_DOM_TEXT_CLEAR) {
    if (host.fields.erase(slot)) host.fieldContentChanged(slot);
    return 0;
  }
  auto found = host.fields.find(slot);
  if (command != PEACH_DOM_TEXT_READ) {
    uint32_t args[4];
    if (!request || requestSize < sizeof(args) || (requestSize - sizeof(args)) % 2 ||
        command > PEACH_DOM_TEXT_REPLACE)
      return 0;
    std::memcpy(args, request, sizeof(args));
    auto [flags, start, end, mode] = args;
    std::u16string value((requestSize - sizeof(args)) / 2, u'\0');
    std::memcpy(value.data(), request + sizeof(args), value.size() * 2);
    if (command == PEACH_DOM_TEXT_CONFIGURE) {
      auto [field, created] = host.fields.try_emplace(slot);
      found = field;
      const bool reset = created ||
          ((field->second.flags ^ flags) & (PEACH_DOM_TEXT_SELECTABLE | PEACH_DOM_TEXT_MULTILINE));
      if (reset) {
        normalize(value, flags);
        const auto cursor = flags & PEACH_DOM_TEXT_MULTILINE ? 0u : static_cast<uint32_t>(value.size());
        field->second = {std::move(value), cursor, cursor, 0, flags};
      }
      field->second.flags = flags;
      field->second.maxLength = start;
      if ((flags & PEACH_DOM_TEXT_MULTILINE) && (created || field->second.rows != mode)) {
        field->second.rows = mode;
        host.fieldRowsChanged(slot, created);
      }
      if (!(flags & PEACH_DOM_TEXT_MULTILINE) || reset) host.fieldContentChanged(slot);
    } else {
      if (found == host.fields.end()) return 0;
      auto& field = found->second;
      if (command == PEACH_DOM_TEXT_VALUE) {
        normalize(value, field.flags);
        if (field.value != value) {
          field.value = std::move(value);
          field.start = field.end = static_cast<uint32_t>(field.value.size());
          field.direction = 0;
          host.fieldContentChanged(slot);
        }
      } else if (field.flags & PEACH_DOM_TEXT_SELECTABLE) {
        const auto length = static_cast<uint32_t>(field.value.size());
        uint32_t direction = 0;
        if (command == PEACH_DOM_TEXT_SELECTION) {
          direction = mode <= 2 ? mode : 0;
        } else {
          if (mode & 4) {
            start = field.start;
            end = field.end;
          }
          if (start > end) return 0;
          start = std::min(start, length);
          end = std::min(end, length);
          normalize(value, field.flags);
          const uint32_t inserted = static_cast<uint32_t>(value.size());
          const uint32_t newEnd = start + inserted;
          field.value.replace(start, end - start, value);
          switch (mode & 3) {
            case 1: end = newEnd; break;
            case 2: end = start; break;
            case 3: start = end = newEnd; break;
            default: {
              const auto adjusted = [&](uint32_t index, uint32_t within) {
                if (index > end) return index - end + newEnd;
                return index > start ? within : index;
              };
              const uint32_t nextStart = adjusted(field.start, start);
              end = adjusted(field.end, newEnd);
              start = nextStart;
              break;
            }
          }
        }
        end = std::min(end, static_cast<uint32_t>(field.value.size()));
        start = std::min(start, end);
        select(host, node, field, start, end, direction);
        if (command == PEACH_DOM_TEXT_REPLACE) host.fieldContentChanged(slot);
      }
    }
  }
  if (found == host.fields.end()) return 0;
  const auto& field = found->second;
  const uint32_t header[] = {field.flags, field.start, field.end, field.direction};
  const size_t bytes = field.value.size() * 2;
  const size_t needed = sizeof(header) + bytes;
  if (reply && replySize >= needed) {
    std::memcpy(reply, header, sizeof(header));
    std::memcpy(reply + sizeof(header), field.value.data(), bytes);
  }
  return needed;
}

uint32_t peach_core_impl::domTextWillEdit(FocusHost& host, peach_node node, uint32_t start,
                                          uint32_t end, peach_dom_edit_kind kind,
                                          const uint16_t* data, size_t length) {
  if (kind > PEACH_DOM_EDIT_COMPOSITION || (!data && length)) return 0;
  std::u16string text;
  if (length) text.assign(data, data + length);
  return edit(host, node, start, end, kind, std::move(text), true);
}

void peach_core_impl::domTextDidEdit(FocusHost& host, int slot, const uint16_t* value,
                                     size_t valueLength, uint32_t start, uint32_t end,
                                     peach_dom_edit_kind kind, const uint16_t* data,
                                     size_t length) {
  if ((!value && valueLength) || (!data && length)) return;
  auto found = host.fields.find(slot);
  if (found == host.fields.end()) return;
  auto& field = found->second;
  std::u16string next;
  if (valueLength) next.assign(value, value + valueLength);
  normalize(next, field.flags);
  const bool changed = field.value != next;
  if (!changed && kind != PEACH_DOM_EDIT_COMPOSITION) return;
  field.value = std::move(next);
  field.end = std::min(end, static_cast<uint32_t>(field.value.size()));
  field.start = std::min(start, field.end);
  field.direction = 0;
  if (!changed) return;
  if (host.fieldContentChanged(slot) && host.measuresFields())
    host.settleLayout();
  const auto& client = host.focus.client;
  if (client.text) client.text(client.user, host.handle(slot), false, kind, data, length);
}

uint32_t peach_core_impl::domTextComposition(FocusHost& host, int slot, peach_dom_edit_kind phase,
                                             const uint16_t* data, size_t length) {
  if (phase < PEACH_DOM_COMPOSITION_START || phase > PEACH_DOM_COMPOSITION_END ||
      (!data && length))
    return 0;
  const auto field = host.fields.find(slot);
  if (field == host.fields.end() ||
      (phase != PEACH_DOM_COMPOSITION_END &&
       (field->second.flags & (PEACH_DOM_TEXT_DISABLED | PEACH_DOM_TEXT_READ_ONLY))))
    return 0;
  const auto& client = host.focus.client;
  if (client.text) client.text(client.user, host.handle(slot), false, phase, data, length);
  return 1;
}

bool peach_core_impl::domTextEditRange(FocusHost& host, peach_node node, uint32_t start,
                                      uint32_t end, std::u16string text) {
  const auto kind = text.empty() ? PEACH_DOM_EDIT_BACKSPACE : PEACH_DOM_EDIT_INSERT;
  return edit(host, node, start, end, kind, std::move(text));
}

bool peach_core_impl::domTextEditSelection(FocusHost& host, int slot, peach_dom_edit_kind kind,
                                            std::u16string text) {
  const auto field = host.fields.find(slot);
  return field != host.fields.end() &&
      edit(host, host.handle(slot), field->second.start, field->second.end, kind, std::move(text));
}

bool peach_core_impl::domTextKey(FocusHost& host, int slot, const peach_key_event& key) {
  const auto found = host.fields.find(slot);
  if (found == host.fields.end()) return false;
  auto& field = found->second;
  uint32_t start = field.start, end = field.end;
  const auto length = static_cast<uint32_t>(field.value.size());
  const auto node = host.handle(slot);
  const std::string_view name(key.key, key.key_len);
  const bool shift = modifier(key, PEACH_KEY_SHIFT);
  const bool alt = modifier(key, PEACH_KEY_ALT);
  const bool mod = modifier(key, PEACH_KEY_META) || modifier(key, PEACH_KEY_CONTROL);
  const bool anyCommand = mod || alt;
  const bool selectable = (field.flags & PEACH_DOM_TEXT_SELECTABLE) != 0;
  const bool multiline = (field.flags & PEACH_DOM_TEXT_MULTILINE) != 0;
  if (!anyCommand && name == "Escape" && host.device().personality == PEACH_PERSONALITY_IOS &&
      !(field.flags & (PEACH_DOM_TEXT_DISABLED | PEACH_DOM_TEXT_READ_ONLY))) {
    move(host, -1, PEACH_FOCUS_ORIGIN_KEYBOARD, false);
    return true;
  }
  const auto clearDesiredX = [&]() {
    field.desiredArrowX = std::numeric_limits<double>::quiet_NaN();
  };
  if (selectable && mod && !alt && (name == "a" || name == "A")) {
    clearDesiredX();
    select(host, node, field, 0u, length, length ? 1u : 0u);
    return true;
  }
  if (selectable && mod && !alt && (name == "z" || name == "Z")) {
    const auto step = field.history.begin(shift, field.value);
    if (!step) return false;
    clearDesiredX();
    const auto at = static_cast<uint32_t>(step->start);
    const auto restored = at + static_cast<uint32_t>(step->original.size());
    const bool applied = edit(host, node, at, at + static_cast<uint32_t>(step->length),
        step->original.empty() ? PEACH_DOM_EDIT_BACKSPACE : PEACH_DOM_EDIT_INSERT, step->original);
    const auto edited = host.fields.find(host.resolve(node));
    if (edited == host.fields.end()) return true;
    edited->second.history.end();
    // uikit selects the text an undo brings back
    if (applied && !shift && restored <= edited->second.value.size())
      select(host, node, edited->second, at, restored, 0u);
    return true;
  }
  if (selectable &&
      (name == "ArrowLeft" || name == "ArrowRight" || name == "ArrowUp" ||
       name == "ArrowDown" || name == "Home" || name == "End")) {
    const uint32_t caret = start != end && field.direction == 2 ? start : end;
    const uint32_t anchor = start != end ? (field.direction == 2 ? end : start) : start;
    uint32_t next = caret;
    const auto visualEdge = [&](uint32_t from, bool toEnd) -> uint32_t {
      if (const auto hit = host.fieldVisualLineEdge(slot, from, toEnd))
        return std::min(*hit, length);
      return toEnd ? lineEnd(field.value, from) : lineStart(field.value, from);
    };
    if (name == "ArrowLeft") {
      clearDesiredX();
      if (!shift && !anyCommand && start != end) next = start;
      else if (mod) next = visualEdge(caret, false);
      else if (alt) next = stepWord(field.value, caret, false);
      else next = stepLeft(field.value, caret);
    } else if (name == "ArrowRight") {
      clearDesiredX();
      if (!shift && !anyCommand && start != end) next = end;
      else if (mod) next = visualEdge(caret, true);
      else if (alt) next = stepWord(field.value, caret, true);
      else next = stepRight(field.value, caret);
    } else if (name == "Home") {
      clearDesiredX();
      next = (mod || !multiline) ? 0u : visualEdge(caret, false);
    } else if (name == "End") {
      clearDesiredX();
      next = (mod || !multiline) ? length : visualEdge(caret, true);
    } else if (name == "ArrowUp") {
      if (mod || !multiline) {
        clearDesiredX();
        next = 0u;
      } else {
        const uint32_t from = !shift && start != end ? start : caret;
        if (const auto hit = host.fieldVerticalCaret(slot, from, true, field.desiredArrowX)) {
          next = std::min(*hit, length);
        } else {
          const uint32_t ls = lineStart(field.value, from);
          if (ls == 0u) next = 0u;
          else {
            const uint32_t col = from - ls;
            const uint32_t prevEnd = ls - 1u;
            const uint32_t prevStart = lineStart(field.value, prevEnd);
            next = clampSurrogate(field.value, std::min(prevEnd, prevStart + col));
          }
        }
      }
    } else if (name == "ArrowDown") {
      if (mod || !multiline) {
        clearDesiredX();
        next = length;
      } else {
        const uint32_t from = !shift && start != end ? end : caret;
        if (const auto hit = host.fieldVerticalCaret(slot, from, false, field.desiredArrowX)) {
          next = std::min(*hit, length);
        } else {
          const uint32_t le = lineEnd(field.value, from);
          if (le >= length) next = length;
          else {
            const uint32_t col = from - lineStart(field.value, from);
            const uint32_t nextStart = le + 1u;
            const uint32_t nextEnd = lineEnd(field.value, nextStart);
            next = clampSurrogate(field.value, std::min(nextEnd, nextStart + col));
          }
        }
      }
    }
    if (shift) {
      select(host, node, field, std::min(anchor, next), std::max(anchor, next),
             anchor == next ? 0u : next < anchor ? 2u : 1u);
    } else {
      select(host, node, field, next, next, 0u);
    }
    return true;
  }
  if (!anyCommand && name == "Enter" && multiline) {
    clearDesiredX();
    edit(host, node, start, end, PEACH_DOM_EDIT_NEWLINE, {});
    return true;
  }
  if (!mod && (name == "Backspace" || name == "Delete")) {
    clearDesiredX();
    if (name == "Backspace") {
      if (start == end && start)
        start = alt ? stepWord(field.value, start, false) : stepLeft(field.value, start);
      edit(host, node, start, end, PEACH_DOM_EDIT_BACKSPACE, {});
    } else {
      if (start == end && end < length)
        end = alt ? stepWord(field.value, end, true) : stepRight(field.value, end);
      edit(host, node, start, end, PEACH_DOM_EDIT_DELETE, {});
    }
    return true;
  }
  if (anyCommand || name.empty() || name.size() > 4) return false;
  const auto first = static_cast<uint8_t>(name.front());
  const size_t units = first < 0x80 ? 1 : first < 0xe0 ? 2 : first < 0xf0 ? 3 : 4;
  if (name.size() != units || first < 0x20 || first == 0x7f) return false;
  clearDesiredX();
  edit(host, node, start, end, PEACH_DOM_EDIT_INSERT, peach::utf16(name));
  return true;
}
