#pragma once

#include <cstddef>
#include <cstdint>
#include <string_view>
#include <vector>

#include "../core/peach_core.h"

class SkCanvas;
class SkSurface;

namespace peach_text_input {

enum class EditMenuAction {
  cut, copy, paste, autoFill, lookUp, translate, more, searchWeb, share, selectWord, selectAll
};
// what decides a menu's items; the app publishes these and the compositor rebuilds the same list
enum EditMenuFact : uint32_t {
  kMenuIOS = 1, kMenuEditable = 2, kMenuSecure = 4, kMenuClipboard = 8, kMenuExpanded = 16,
  kMenuSelected = 32, kMenuPartial = 64, kMenuHasText = 128,
};
struct EditMenuItem {
  EditMenuAction action;
  int section = 0;
  bool symbol = false, shelf = false, submenu = false;
};
std::vector<EditMenuItem> editMenuItems(uint32_t facts);
// expand: the full menu the page button opens from the bar
void showEditMenu(peach_node editor, bool canPaste, bool expand = false);
void dismissEditMenu(peach_node editor);
void tickEditMenu(double time);
// the magnifier over the line of text at a touch; it and the menu are never open together.
// grows: it opens from a point, as a dragged handle's does, not at full size
void showTextLoupe(peach_node editor, double x, double y, bool grows);
void hideTextLoupe(peach_node editor);
peach_node editMenuEditor();
// the hit item's EditMenuAction, -2 inside the menu but on no item, -1 outside it
int hitEditMenu(double x, double y);
struct EditMenuAccessibilityEntry {
  std::u16string_view label;
  double x, y, width, height;
};
std::vector<EditMenuAccessibilityEntry> editMenuAccessibilityEntries();
void addEditMenuDamage(int root, int damageId, double width, double height);
void drawEditMenu(SkCanvas* canvas, SkSurface* surface, int root, double dpr, double time,
                  double glassSurface, bool dark);

bool peach_text_edit_menu_any();
std::vector<double> peach_text_edit_menu_pack(int slot);
void peach_text_edit_menu_adopt(int slot, const uint8_t* bytes, size_t length);

struct EditMenuHostHooks {
  // returns true when `node` holds a simulator text field; writes ios, secure, editable,
  // focused, selectionActive, valueLength, and coversAll
  bool (*inspectField)(peach_node node, bool* ios, bool* secure, bool* editable,
                       bool* isFocused, bool* selectionActive, size_t* valueLength,
                       bool* coversAll) = nullptr;
  // returns keyboard screenY when visible for `editor`, else fallbackBottom
  double (*keyboardBottom)(peach_node editor, double fallbackBottom) = nullptr;
  // draws an sf symbol centered on a point
  void (*drawSymbol)(SkCanvas* canvas, std::string_view name, double size, bool semibold,
                     uint32_t rgba, double x, double y) = nullptr;
};
EditMenuHostHooks& editMenuHostHooks();

}  // namespace peach_text_input
