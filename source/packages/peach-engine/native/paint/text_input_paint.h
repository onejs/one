#pragma once
#include <cstdint>
class SkCanvas;
namespace peach_text_input {
enum class PaintStage { highlight, readonlyHighlight, handles, caret };
enum PaintFlags : uint32_t { omitCaret = 1, inputHandlesOnly = 2, textHandlesOnly = 4 };
constexpr int kSelectionRecordSize = 35;
void prepareSelection(int slot, const double* paragraph, double* out);
bool prepareSelectionParagraph(uint64_t node);
bool prepareSelectionGeometry(uint64_t node);
bool isFocused(int slot);
// the text of the focused input draws its caret live every frame
bool holdsCaret(int slot);
// what the slot draws for editing, its selection and caret; 0 when it draws neither
uint64_t editingPaintKey(int slot);
bool isField(int slot);
int textFieldOwner(int paragraph);
// a childless node of another kind that holds its own string paints it as a text leaf
bool ownsString(int slot);
struct ClearButton {
  double font = 0, centerX = 0, centerY = 0, left = 0;
  void (*paint)(SkCanvas*, double, double, double) = nullptr;
};
inline ClearButton (*clearButton)(int slot) = nullptr;
// the font of the clear button a swiftui field shows, 0 when it shows none. it crosses to the
// drawing instance with the caret, since only the app's instance holds the field
inline double (*fieldClearFont)(int field) = nullptr;
inline bool fieldsShowClear = false;
double importedClearFont(int text);
inline bool (*cursorCaptureHook)(bool active) = nullptr;
// an android field's underline, between its background and its border
void paintUnderline(SkCanvas* canvas, int slot, double x, double y, double w, double h,
                    double opacity);
void paintTextInput(PaintStage stage, int slot, SkCanvas* canvas, double x, double y,
                    double dpr, uint32_t flags = 0);
bool hasCaretScroll();
void finishCaretPaint(double* receipt);
enum class CursorOperation { set, move, capture, clear, tick, rect, debug };
enum CursorEffect { cancelCursorTimer = 1, scheduleCursorTimer = 2, renderCursor = 4, damageCursor = 8 };
const double* cursorCommand(uint64_t node, const double* request);
const double* visualBufferData();
}
