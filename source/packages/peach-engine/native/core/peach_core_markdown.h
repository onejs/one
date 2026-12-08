#ifndef PEACH_CORE_MARKDOWN_H_
#define PEACH_CORE_MARKDOWN_H_

#include "peach_core.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct peach_markdown peach_markdown;

// with an element callback, a document mounts the html element tree a browser builds for it
// and the callback gives each node its element; stylesheets then style it as on the web
typedef enum peach_markdown_element_kind {
  PEACH_MARKDOWN_ELEMENT_TEXT = 0,
  PEACH_MARKDOWN_ELEMENT_P,
  PEACH_MARKDOWN_ELEMENT_HEADING,
  PEACH_MARKDOWN_ELEMENT_BLOCKQUOTE,
  PEACH_MARKDOWN_ELEMENT_UL,
  PEACH_MARKDOWN_ELEMENT_OL,
  PEACH_MARKDOWN_ELEMENT_LI,
  PEACH_MARKDOWN_ELEMENT_TASK,
  PEACH_MARKDOWN_ELEMENT_PRE,
  PEACH_MARKDOWN_ELEMENT_CODE_BLOCK,
  PEACH_MARKDOWN_ELEMENT_CODE_LINE,
  PEACH_MARKDOWN_ELEMENT_TOKEN,
  PEACH_MARKDOWN_ELEMENT_HR,
  PEACH_MARKDOWN_ELEMENT_TABLE_SCROLL,
  PEACH_MARKDOWN_ELEMENT_TABLE,
  PEACH_MARKDOWN_ELEMENT_THEAD,
  PEACH_MARKDOWN_ELEMENT_TBODY,
  PEACH_MARKDOWN_ELEMENT_TR,
  PEACH_MARKDOWN_ELEMENT_TH,
  PEACH_MARKDOWN_ELEMENT_TD,
  PEACH_MARKDOWN_ELEMENT_IMAGES,
  PEACH_MARKDOWN_ELEMENT_IMAGE_FRAME,
  PEACH_MARKDOWN_ELEMENT_IMG,
  PEACH_MARKDOWN_ELEMENT_A,
  PEACH_MARKDOWN_ELEMENT_STRONG,
  PEACH_MARKDOWN_ELEMENT_EM,
  PEACH_MARKDOWN_ELEMENT_DEL,
  PEACH_MARKDOWN_ELEMENT_CODE,
} peach_markdown_element_kind;

typedef struct peach_markdown_element {
  uint32_t kind;
  // a heading's level, an ordered list's start, a task's checked state, a cell's
  // alignment (1 left, 2 center, 3 right), a token's scope or an image's float side
  uint32_t detail;
  // a link's url, an image's alt text or a code block's language
  const char* text;
  size_t text_len;
  // an html image's authored width (PEACH_STYLE_POINT or PERCENT; 0 when unset)
  uint32_t width_unit;
  double width;
} peach_markdown_element;

typedef peach_status (*peach_markdown_element_fn)(void* context, peach_txn* txn, peach_node node,
    const peach_markdown_element* element);

typedef struct peach_markdown_options {
  double font_size;
  double code_font_size;
  double block_spacing;
  // inline images are square; an image alone in its paragraph fills the width
  double inline_image_size, image_height;
  float foreground[4], background[4], link[4], code_background[4];
  const char* code_font_family;
  size_t code_font_family_len;
  peach_markdown_element_fn element;
  void* element_context;
} peach_markdown_options;

typedef enum peach_markdown_kind {
  PEACH_MARKDOWN_PARAGRAPH = 0,
  PEACH_MARKDOWN_HEADING,
  PEACH_MARKDOWN_QUOTE,
  PEACH_MARKDOWN_LIST,
  PEACH_MARKDOWN_ITEM,
  PEACH_MARKDOWN_CODE,
  PEACH_MARKDOWN_RULE,
  PEACH_MARKDOWN_TABLE,
  PEACH_MARKDOWN_TABLE_SECTION,
  PEACH_MARKDOWN_TABLE_ROW,
  PEACH_MARKDOWN_TABLE_CELL,
  PEACH_MARKDOWN_IMAGE,
  PEACH_MARKDOWN_CODE_LINE,
} peach_markdown_kind;

typedef struct peach_markdown_block {
  peach_node node;
  uint32_t kind;
  uint32_t depth;
  uint32_t detail;
  const char* language;
  size_t language_len;
} peach_markdown_block;

typedef enum peach_markdown_format {
  PEACH_MARKDOWN_BOLD = 1,
  PEACH_MARKDOWN_ITALIC = 2,
  PEACH_MARKDOWN_STRIKE = 4,
  PEACH_MARKDOWN_INLINE_CODE = 8,
  PEACH_MARKDOWN_LINK = 16,
} peach_markdown_format;

// an html <img align> floats beside its paragraph, which wraps around it
typedef enum peach_markdown_align {
  PEACH_MARKDOWN_INLINE = 0,
  PEACH_MARKDOWN_FLOAT_LEFT,
  PEACH_MARKDOWN_FLOAT_RIGHT,
} peach_markdown_align;

typedef enum peach_markdown_token {
  PEACH_MARKDOWN_PLAIN = 0,
  PEACH_MARKDOWN_KEYWORD,
  PEACH_MARKDOWN_STRING,
  PEACH_MARKDOWN_NUMBER,
  PEACH_MARKDOWN_COMMENT,
  PEACH_MARKDOWN_FUNCTION,
  PEACH_MARKDOWN_TYPE,
  PEACH_MARKDOWN_PROPERTY,
  PEACH_MARKDOWN_TAG,
  PEACH_MARKDOWN_ATTRIBUTE,
  PEACH_MARKDOWN_OPERATOR,
  PEACH_MARKDOWN_PUNCTUATION,
  PEACH_MARKDOWN_INSERTED,
  PEACH_MARKDOWN_DELETED,
} peach_markdown_token;

typedef struct peach_markdown_run {
  peach_node node;
  uint32_t format;
  uint32_t token;
  uint32_t image;
  const char* target;
  size_t target_len;
  // an image's alt text
  const char* alt;
  size_t alt_len;
  // an html image's float side and authored width (PEACH_STYLE_POINT or PERCENT; 0 when unset)
  uint32_t align, width_unit;
  double width;
} peach_markdown_run;

typedef struct peach_markdown_stats {
  uint64_t source_bytes;
  uint64_t parsed_bytes;
  uint64_t appends;
  uint64_t node_writes;
  uint32_t blocks;
  uint32_t sealed_blocks;
  uint32_t pending_utf8_bytes;
  uint32_t finished;
} peach_markdown_stats;

typedef struct peach_markdown_task {
  peach_node marker;
  uint32_t index, checked;
  const char* text;
  size_t text_len;
} peach_markdown_task;

typedef struct peach_markdown_tail_range {
  peach_node node;
  size_t start, end;
} peach_markdown_tail_range;

typedef struct peach_markdown_block_type {
  uint32_t kind, detail;
} peach_markdown_block_type;

typedef struct peach_markdown_presentation {
  peach_node node, task_marker, content;
  uint64_t key, revision;
  uint32_t kind, detail, depth, container;
  peach_markdown_block_type preceding;
  peach_node marker;
} peach_markdown_presentation;

void peach_markdown_default_options(peach_markdown_options* out);
// creates an unparented root. insert it in a normal row or bind it as a
// list row; core layout then preserves that list's measured scroll anchor.
peach_status peach_markdown_create(peach_core* core, peach_surface surface,
    const peach_markdown_options* options, peach_markdown** out);
peach_node peach_markdown_root(const peach_markdown* markdown);
// each append commits directly to core records. input may end within a
// utf-8 character or crlf pair. invalid utf-8 rejects the entire append.
peach_status peach_markdown_append(peach_markdown* markdown, const char* utf8, size_t len);
peach_status peach_markdown_finish(peach_markdown* markdown);
// snapshot edits take an lf-normalized suffix. the sealed prefix length is in utf-16 units.
#ifdef __wasm__
peach_status peach_markdown_prefetch(const char* utf8, size_t len, uint32_t streaming);
#endif
peach_status peach_markdown_mount_snapshot(peach_core* core, peach_surface surface,
    peach_node parent, const peach_markdown_options* options, const char* utf8,
    size_t len, uint32_t streaming, peach_markdown** out);
peach_status peach_markdown_patch_snapshot(peach_markdown* markdown, const char* utf8,
    size_t len, uint32_t replace_open, uint32_t streaming);
size_t peach_markdown_sealed_source_length(const peach_markdown* markdown);
peach_status peach_markdown_presentation_read(const peach_markdown* markdown,
    uint32_t index, peach_markdown_presentation* out);
// the root becomes a core list content node inside a scroll view. range
// events target the root; pass them to window to materialize those blocks.
peach_status peach_markdown_virtualize(peach_markdown* markdown, double estimate,
    double lead, uint32_t follow_end);
peach_status peach_markdown_window(peach_markdown* markdown, uint32_t first, uint32_t end);
uint32_t peach_markdown_row_count(const peach_markdown* markdown);
peach_status peach_markdown_row_key(const peach_markdown* markdown, uint32_t index, uint64_t* out);
// release before destroying the core, outside an active transaction
peach_status peach_markdown_destroy(peach_markdown* markdown);
peach_status peach_markdown_get_stats(const peach_markdown* markdown, peach_markdown_stats* out);
// block metadata in document order; borrowed until the next append
peach_status peach_markdown_read(const peach_markdown* markdown, uint32_t index,
    peach_markdown_block* out);
uint32_t peach_markdown_run_count(const peach_markdown* markdown, uint32_t block);
peach_status peach_markdown_run_read(const peach_markdown* markdown, uint32_t block,
    uint32_t index, peach_markdown_run* out);
// task text is borrowed until the next task read, append or destroy.
peach_status peach_markdown_task_read(peach_markdown* markdown, uint32_t block,
    peach_markdown_task* out);
peach_status peach_markdown_task_toggle(peach_markdown* markdown, uint32_t block,
    peach_markdown_task* out);
// visible text length in utf-16 units; tail ranges use paragraph-local utf-8 bytes.
size_t peach_markdown_text_length(const peach_markdown* markdown);
peach_status peach_markdown_tail_ranges(const peach_markdown* markdown, size_t previous_length,
    peach_markdown_tail_range* out, size_t cap, size_t* count);
// resolve a tapped text run's node to its authored link or image target
peach_status peach_markdown_target(const peach_markdown* markdown, peach_node node,
    const char** utf8, size_t* len);

#ifdef __cplusplus
}
#endif
#endif
