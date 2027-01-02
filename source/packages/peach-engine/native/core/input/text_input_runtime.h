#ifndef PEACH_CORE_INPUT_TEXT_INPUT_RUNTIME_H_
#define PEACH_CORE_INPUT_TEXT_INPUT_RUNTIME_H_

#include "../host_handle.h"
#include "../scene_slots.h"
#include <array>
#include <memory>
#include <optional>
#include <string>
#include <string_view>

namespace peach_text_input {
class Drive;
int committedAutoFocus(peach_node root);
peach_node adjacentInput(peach_node root, peach_node current, int direction, bool toolbar);
using InputLayout = std::array<double, 15>;
peach_node inputNodeAtSlot(int slot);
uint32_t inputFacts(peach_node node);
double keyboardOffsetFor(std::u16string_view id);
int fieldTextChild(peach_node node);
std::optional<bool> fieldIsEmpty(peach_node node);
// x and y from the caret we would draw, and its height. no height hides it
std::optional<std::array<double, 3>> authoredCaret(peach_node node);
struct StaticTextGrab { peach_node host; double anchor; };
peach_node staticTextHost(int slot);
std::optional<StaticTextGrab> grabStaticText(double x, double y);
int selectStaticWord(int slot, double x, double y);
bool clearStaticText();
bool moveStaticText(StaticTextGrab grab, double x, double y);
bool hasStaticTextSelection(peach_node node);
std::optional<std::u16string> copyStaticTextSelection(peach_node node);
bool selectAllStaticText(peach_node node);
void clearTapTracking();
void trackTap(peach_node node);
bool inputParked(peach_node node);
bool scrollDetachesPress(peach_node press, peach_node scroll);
enum KeyboardDismissMode { kKeepKeyboard, kDismissKeyboard, kDismissAndSwallow };
KeyboardDismissMode keyboardTapDismissMode(int slot, int press_slot);
bool scrollDismissesKeyboard(peach_node scroll);
int editableTapField(int slot, peach_node control);
bool readInputLayout(int slot, bool ios, InputLayout& result);
std::optional<InputLayout> readEditorLayout(int slot, double x, double y, double width,
                                            double height, double bottom, double caret);
enum FieldEditRef {
  kFieldFocus = 1, kFieldBlur, kFieldClear, kFieldCopy = 7, kFieldCursor, kFieldRange,
  kFieldWord, kFieldPaste, kFieldShowEditMenu, kFieldSelectWordAtCaret, kFieldSelectAll, kFieldFocusSelection,
  kFieldEditMenuItem,
};
bool usesGuestDrive(peach_node node);
bool tapGuestField(peach_node node, double x, double y, double time);
double dispatchFieldRef(peach_node node, int operation, double start, double end);
// undo, redo and paste, each true while a field being edited can do it
std::array<bool, 3> editActions(peach_node node);
std::optional<int> guestTextPosition(peach_node node, double x, double y, bool handle);
bool guestTextInRange(peach_node node, double x, double y, int start, int end);
std::optional<peach_rect> editMenuAnchor(peach_node node);
// the middle, on the surface, of the line of text at a point
std::optional<double> lineCentre(peach_node node, double x, double y);

struct FocusInfo {
  double tag, current, count, secure;
  std::array<std::optional<std::u16string>, 5> strings;
};
enum FocusChange {
  kNotifyFocus = 1, kNotifyKeyboardOffset = 2, kFocusTimeline = 4,
  kFocusOwner = 8, kFocusFieldChanged = 16,
};
struct FocusState {
  peach_node node = PEACH_NODE_NONE;
  double lane[2] = {-1, 0};
  bool bound = false;
  std::optional<FocusInfo> info;
  // the javascript editor that owns focus, held by handle
  peach::HostHandle editor;
  double editor_token = 0;
  Drive* drive = nullptr;
};
inline FocusState& focusState() { static FocusState state; return state; }
void notifyDriveFocusChanged(int changes);
void notifyDriveLayoutChanged(int slot);
void retireGuestFocus(peach_node node, int slot, int driveOwner);
// the focused editor, borrowed; 0 when `slot` or `token` no longer owns focus
peach_handle focusedEditorClient(int slot = -1, std::optional<double> token = std::nullopt);
inline bool focused(peach_node node) {
  return node && focusState().node == node && focusState().lane[1] == 0;
}
}
// `editor` is a handle the focus state adopts
extern "C" int peach_set_focused_editor(int slot, peach_handle editor, double token);
#endif
