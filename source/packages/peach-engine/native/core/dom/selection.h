#pragma once

#include "host.h"
#include "../peach_core_focus.h"
#include "../peach_core_text.h"
#include <limits>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <utility>
#include <vector>

namespace peach_core_impl {

struct TextSelection {
  struct Press {
    peach_text_point start{}, fixed{};
    peach_node column = 0;
    uint32_t pointer = 0, clicks = 1;
    double x = 0, y = 0, time = 0;
    bool touch = false, dragging = false, cancelledArena = false, extending = false;
    // a drag's last point and its next autoscroll frame, infinite while no scroller moves
    double lastX = 0, lastY = 0, scrollAt = std::numeric_limits<double>::infinity();
  };
  peach_text_point anchor{}, focus{};
  std::map<int, std::vector<std::pair<size_t, size_t>>> ranges;
  std::string text;
  std::optional<Press> press;
  peach_text_point lastClick{};
  double lastClickTime = -std::numeric_limits<double>::infinity();
  double lastClickX = 0, lastClickY = 0;
  uint32_t clickCount = 0;
  uint64_t generation = 0;
  bool dirty = false, handles = false;
};

class SelectionHost : public DomTree {
 public:
  explicit SelectionHost(TextSelection& selection) : selection(selection) {}

  TextSelection& selection;

  virtual uint64_t transactionGeneration() const = 0;
  virtual uint8_t userSelect(int slot) const = 0;
  virtual bool hidden(int slot) = 0;
  virtual bool textSpan(int slot) = 0;
  virtual const peach_text_record* textRecord(int slot) = 0;
#ifndef PEACH_NO_INLINE_LAYOUT
  virtual peach_status rangeRects(int slot, size_t start, size_t end, peach_rect*, size_t, size_t*) = 0;
#endif
  virtual bool localPoint(int slot, double& x, double& y) = 0;
  virtual bool inlineCaret(int slot, double x, double y, size_t* byte) = 0;
  virtual size_t paragraphHit(int slot, const peach_text_record&, double width, double height,
                              double x, double y) = 0;
  virtual peach_rect bounds(int slot) = 0;
  virtual peach_rect projectBox(int slot, peach_rect) = 0;
  virtual void invalidateTextPaint(int slot) = 0;
  virtual void selectionChanged() = 0;
  virtual bool copyText(std::string_view) = 0;
  // a programmatic scroll of a scroll container, clamped to its range
  virtual void scrollTo(int slot, double x, double y) = 0;
  // a scroll container the person can scroll, which a held selection drag may scroll too
  virtual bool userScrolls(int slot) = 0;
};

enum class TextPointer { Pass, Consume, Cancel };

int textSelectionLevel(SelectionHost&, int slot);
int textRangeRoot(SelectionHost&, int hit);
std::string_view textLookupAt(SelectionHost&, int hit, double x, double y, bool selectedOnly,
                              peach_rect& box);
std::span<const std::pair<size_t, size_t>> textSelectedRanges(const TextSelection&, int slot);
peach_status textSelectionSet(SelectionHost&, peach_text_point anchor, peach_text_point focus);
void textSelectionRefresh(SelectionHost&);
bool textSelectionCopy(SelectionHost&);
TextPointer textSelectionPointer(SelectionHost&, peach_pointer_phase, const peach_pointer_point&,
                                 int hit, double time);
void textSelectionFrame(SelectionHost&, double time);
double textSelectionNextFrame(const TextSelection&);
bool textSelectionKey(SelectionHost&, const peach_key_event&);
size_t selectionHighlights(SelectionHost&, int slot, peach_rect*, size_t);
uint32_t selectionHandles(SelectionHost&, peach_rect* start, peach_rect* end);
size_t selectionIO(SelectionHost&, uint32_t command, const uint8_t* request, size_t requestSize,
                   uint8_t* reply, size_t replySize);

struct SelectionUnit {
  int slot;
  bool breakBefore;
};
// the paragraphs a range selection pressed in slot may cover, in document order: every
// range-selectable paragraph under the pressed paragraph's nearest clipping ancestor
std::vector<SelectionUnit> textSelectionScope(SelectionHost&, int slot);
std::string_view textParagraphText(SelectionHost&, int paragraph);
// the paragraph byte nearest a point in its border box, SIZE_MAX for none
size_t textParagraphCaret(SelectionHost&, int paragraph, double x, double y);
// a paragraph byte range's rects in its border box, line by line
std::vector<peach_rect> textParagraphRects(SelectionHost&, int paragraph, size_t start, size_t end);

}  // namespace peach_core_impl
