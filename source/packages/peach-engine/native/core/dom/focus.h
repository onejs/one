#pragma once

#include "host.h"
#include "../peach_core_dom_text.h"
#include "../peach_core_focus.h"
#include "../text_history.h"
#include <array>
#include <functional>
#include <limits>
#include <optional>
#include <span>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace peach_core_impl {

class FocusHost;

// an open modal dialog or auto popover, with the focus it found when it opened
struct Layer {
  int32_t slot;
  peach_node handle, restore;
  bool modal, opened = false, closed = false;
};

// the surface's one focus owner (peach_core_focus.h). Chromium is the
// reference for order, :focus-visible and the defaults keys run.
struct Focus {
  int32_t slot = -1;
  peach_node handle = 0;
  bool visible = false;
  // chromium's input modality: the last key or pointer press decides :focus-visible,
  // and script focus before any press shows it
  bool keyboard = true;
  peach_node spaceTarget = 0;
  // the last pressed node, where a scroll key starts when nothing is focused
  peach_node pressed = 0;
  uint32_t nextPress = 0;
  std::unordered_map<uint32_t, peach_node> pendingPresses;
  // a phone touch that can still be a tap, whose synthesized mousedown moves focus
  struct Tap {
    uint32_t pointer = 0;
    peach_node hit = 0;
    double x = 0, y = 0, timeMs = 0;
    bool live = false;
  } tap;
  // chromium's sequential focus navigation starting point: a node, or the
  // position a removed one left, after a node's subtree or before its children
  enum class StartMode : uint8_t { node, afterSubtree, beforeChildren };
  struct Start {
    peach_node node = 0;
    StartMode mode = StartMode::node;
    uint64_t revision = 0;
    // the node and each ancestor up to the surface's container, with the
    // sibling before each, as of the last topology the start saw
    std::vector<std::pair<peach_node, peach_node>> path;
  } start;
  std::vector<Layer> layers;
  // open closable nodes, oldest first
  std::vector<peach_node> closers;
  peach_focus_client client{};
  peach_focus_native_handler native = nullptr;
  void* nativeUser = nullptr;
  void (*settled)(FocusHost&) = nullptr;
  // the client is dispatching a change; another one waits for it to finish
  bool delivering = false;
  std::vector<peach_focus_change> pending;
};

// a mounted text control's value and selection (peach_core_dom_text.h)
struct DOMText {
  std::u16string value;
  uint32_t start = 0, end = 0, direction = 0, flags = 0;
  uint32_t maxLength = UINT32_MAX;
  uint32_t rows = 2;
  double desiredArrowX = std::numeric_limits<double>::quiet_NaN();
  peach::TextHistory history;
};
using DomTextFields = std::unordered_map<int, DOMText>;

enum class ScrollStep : uint8_t { line, page, document };

// a scene-table host adds per-node focus records, the CSS focus and disabled
// state, text selection keys and scrolling to the tree facts
class FocusHost : public DomTree {
 public:
  FocusHost(Focus& focus, DomTextFields& fields) : focus(focus), fields(fields) {}

  Focus& focus;
  DomTextFields& fields;

  virtual peach_surface surface() const = 0;
  virtual double time() const = 0;
  virtual uint64_t topologyRevision() const = 0;
  virtual uint32_t focusFlags(int slot) const = 0;
  virtual int32_t tabIndex(int slot) const = 0;
  virtual void storeFocus(int slot, uint32_t flags, int32_t tabIndex) = 0;
  // a control matching :disabled, through its own attribute or a fieldset around it
  virtual bool disabled(int slot) = 0;
  // a tap, long press or native view recognizer sits on the slot
  virtual bool pressable(int slot) const = 0;
  virtual void showFocus(int slot, bool visible) = 0;
  // scrolls each container around slot to show it, as chromium reveals a node
  // that script or a key focused
  virtual void reveal(int slot) = 0;
  virtual bool copySelection() = 0;
  virtual bool selectionKey(const peach_key_event&) = 0;
  // the host scrolls natively, so scroll keys reach it
  virtual bool hostScroll() const = 0;
  // a scroll key's default: the first container from slot outward that can
  // move along axis (0 x, 1 y) takes the whole step
  virtual bool keyScroll(int slot, int axis, ScrollStep, double sign) = 0;
  virtual void emit(const peach_event&) = 0;
  // refresh the editor's text; true when its leaf measures again
  virtual bool fieldContentChanged(int slot) = 0;
  virtual void fieldRowsChanged(int slot, bool created) = 0;
  // the leaf measurer sizes fields, so an edit settles layout at once
  virtual bool measuresFields() const = 0;
  // optional visual-line caret geometry for soft-wrapped multiline DOM fields
  virtual std::optional<uint32_t> fieldVerticalCaret(int, uint32_t, bool, double&) {
    return std::nullopt;
  }
  virtual std::optional<uint32_t> fieldVisualLineEdge(int, uint32_t, bool) {
    return std::nullopt;
  }
};

void focusApply(FocusHost&, int slot, uint32_t flags, int32_t tabIndex);
void focusRetire(FocusHost&, int slot);
void focusCommitted(FocusHost&);
// a press moves focus as Chromium's mousedown does on a desktop, at the down.
// a phone tap moves it as UIKit does: into a text field it lands in, nowhere
// from a control, and off the field from other content. hit is the down's
// target; events from `queued` on are the ones this input emitted
void focusPointers(FocusHost&, peach_pointer_phase, std::span<const peach_pointer_point>, int hit,
                   bool stoppedScroll, double timeMs, std::vector<peach_event>& events,
                   size_t queued);
// moves focus to a slot of the surface, or blurs for -1; a slot that cannot
// take focus leaves it where it is
peach_focus_change focusSet(FocusHost&, int slot, peach_focus_origin origin);
peach_status focusRequest(FocusHost&, peach_node node, peach_focus_origin, peach_focus_change*);
bool focusTabbable(FocusHost&, int slot);
std::array<peach_node, 2> focusTabNeighbors(FocusHost&, const std::function<bool(peach_node)>&);
// key carries valid utf-8 and a known phase
void inputKey(FocusHost&, const peach_key_event& key, uint32_t* handled);
// asks the newest closable node to close; false when none is open
bool inputCloseRequest(FocusHost&);

size_t domText(FocusHost&, int slot, peach_dom_text_command command, const uint8_t* request,
               size_t requestSize, uint8_t* reply, size_t replySize);
uint32_t domTextWillEdit(FocusHost&, peach_node node, uint32_t start, uint32_t end,
                         peach_dom_edit_kind kind, const uint16_t* data, size_t length);
void domTextDidEdit(FocusHost&, int slot, const uint16_t* value, size_t valueLength,
                    uint32_t start, uint32_t end, peach_dom_edit_kind kind, const uint16_t* data,
                    size_t length);
uint32_t domTextComposition(FocusHost&, int slot, peach_dom_edit_kind phase, const uint16_t* data,
                            size_t length);
bool domTextKey(FocusHost&, int slot, const peach_key_event& key);
bool domTextEditRange(FocusHost&, peach_node node, uint32_t start, uint32_t end, std::u16string text);
bool domTextEditSelection(FocusHost&, int slot, peach_dom_edit_kind kind, std::u16string text);

}  // namespace peach_core_impl
