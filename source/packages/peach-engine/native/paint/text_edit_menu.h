#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

#include "../core/peach_core.h"

class SkCanvas;
class SkSurface;

namespace peach_text_input {

enum class EditMenuAction { cut, copy, paste, selectWord, selectAll };
void showEditMenu(peach_node editor, bool canPaste);
void dismissEditMenu(peach_node editor);
peach_node editMenuEditor();
int hitEditMenu(double x, double y);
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
};
EditMenuHostHooks& editMenuHostHooks();

}  // namespace peach_text_input
