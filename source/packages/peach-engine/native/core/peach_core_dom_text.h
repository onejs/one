#pragma once

#include "peach_core.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum peach_dom_text_command {
  PEACH_DOM_TEXT_READ = 0,
  PEACH_DOM_TEXT_CONFIGURE = 1,
  PEACH_DOM_TEXT_VALUE = 2,
  PEACH_DOM_TEXT_SELECTION = 3,
  PEACH_DOM_TEXT_REPLACE = 4,
  PEACH_DOM_TEXT_CLEAR = 5,
} peach_dom_text_command;

enum {
  PEACH_DOM_TEXT_SELECTABLE = 1, PEACH_DOM_TEXT_MULTILINE = 2,
  PEACH_DOM_TEXT_READ_ONLY = 4, PEACH_DOM_TEXT_DISABLED = 8,
};

typedef enum peach_dom_edit_kind {
  PEACH_DOM_EDIT_INSERT = 0,
  PEACH_DOM_EDIT_NEWLINE = 1,
  PEACH_DOM_EDIT_BACKSPACE = 2,
  PEACH_DOM_EDIT_DELETE = 3,
  PEACH_DOM_EDIT_PASTE = 4,
  PEACH_DOM_EDIT_COMPOSITION,
  PEACH_DOM_COMPOSITION_START,
  PEACH_DOM_COMPOSITION_UPDATE,
  PEACH_DOM_COMPOSITION_END,
} peach_dom_edit_kind;

// request: flags, start, end, mode (four uint32_t), followed by UTF-16 text.
// reply: flags, selection start, end, direction, followed by the current value.
// returns the required reply size, or zero when the node has no text field.
size_t peach_dom_text(peach_core* core, peach_node node, peach_dom_text_command command,
    const uint8_t* request, size_t request_size, uint8_t* reply, size_t reply_size);

// command 0 sets, 1 reads, and 2 reads the selected UTF-8 text. The endpoint
// packet is two pairs of uint64_t node and byte offset (UINT64_MAX after subtree).
size_t peach_selection_io(peach_core*, peach_surface, uint32_t command,
    const uint8_t* request, size_t request_size, uint8_t* reply, size_t reply_size);
size_t peach_selection_highlights(peach_core*, peach_node paragraph, peach_rect* rects, size_t capacity);
// 0 not selectable, 1 a copy menu only, 2 a selectable range
int peach_text_selectable(peach_core*, peach_node paragraph);
// the paragraphs a range selection pressed in paragraph may cover, in document order, with
// breaks[i] set when a block break comes before out[i]. writes up to cap, returns the total
size_t peach_text_selection_scope(peach_core*, peach_node paragraph, peach_node* out, uint8_t* breaks,
    size_t cap);
// a paragraph's UTF-8 text: writes up to cap bytes, returns its length
size_t peach_text_paragraph_text(peach_core*, peach_node paragraph, char* out, size_t cap);
// the paragraph byte nearest a point in its border box, SIZE_MAX for none
peach_status peach_text_paragraph_caret(peach_core*, peach_node paragraph, double x, double y,
    size_t* byte);
// a paragraph byte range's rects in its border box, line by line: writes up to cap, sets count
peach_status peach_text_paragraph_rects(peach_core*, peach_node paragraph, size_t start, size_t end,
    peach_rect* out, size_t cap, size_t* count);
uint32_t peach_selection_handles(peach_core*, peach_surface, peach_rect* start, peach_rect* end);
int peach_selection_copy(peach_core*, peach_surface);
int peach_selection_dragging(peach_core*, peach_surface);
uint32_t peach_dom_text_will_edit(peach_core* core, peach_node node, uint32_t start, uint32_t end,
    peach_dom_edit_kind kind, const uint16_t* data, size_t length);
void peach_dom_text_did_edit(peach_core* core, peach_node node, const uint16_t* value,
    size_t value_length, uint32_t start, uint32_t end, peach_dom_edit_kind kind,
    const uint16_t* data, size_t length);
uint32_t peach_dom_text_composition(peach_core* core, peach_node node,
    peach_dom_edit_kind phase, const uint16_t* data, size_t length);

#ifdef __cplusplus
}
#endif
