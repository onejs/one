#pragma once

#include "../core/peach_core.h"

class SkCanvas;
class SkSurface;

namespace peach_text_input {

enum class EditMenuAction { cut, copy, paste };
void showEditMenu(peach_node editor, bool canPaste);
void dismissEditMenu(peach_node editor);
peach_node editMenuEditor();
int hitEditMenu(double x, double y);
void drawEditMenu(SkCanvas* canvas, SkSurface* surface, int root, double dpr, double time);

struct EditMenuHostHooks {
  // returns true when `node` holds a simulator text field; writes ios, secure, editable, focused, selectionActive
  bool (*inspectField)(peach_node node, bool* ios, bool* secure, bool* editable,
                       bool* isFocused, bool* selectionActive) = nullptr;
  // returns keyboard screenY when visible for `editor`, else fallbackBottom
  double (*keyboardBottom)(peach_node editor, double fallbackBottom) = nullptr;
};
EditMenuHostHooks& editMenuHostHooks();

}  // namespace peach_text_input
