#ifndef PEACH_CORE_TEXT_H_
#define PEACH_CORE_TEXT_H_

// the core's attributed text: string atoms, interned font descriptors, the
// flattened record of a paragraph and the host shaper that measures it.
// the record has the shape of React Native's Fabric AttributedString; each
// platform's shaper consumes it as that platform's RCTTextLayoutManager does.
#include "peach_core.h"

#ifdef __cplusplus
extern "C" {
#endif

// an interned utf-8 string; equal strings share one atom for the core's
// lifetime. 0 is the empty atom. fontFamily and fontVariationSettings arrive
// as PEACH_STYLE_TEXT style entries and reach descriptors as atoms.
typedef uint32_t peach_atom;
peach_status peach_core_atom(peach_core* core, const char* utf8, size_t len, peach_atom* out);
// borrows the atom's bytes, which live as long as the core
peach_status peach_core_atom_string(peach_core* core, peach_atom atom, const char** utf8, size_t* len);

// fontVariant as React Native's FontVariant bits (attributedstring/primitives.h).
// the style entry carries the union as a number; the descriptor carries the
// OpenType features RCTFontUtils selects for them.
typedef enum peach_font_variant {
  PEACH_FONT_VARIANT_SMALL_CAPS = 1u << 1,         // smcp
  PEACH_FONT_VARIANT_OLDSTYLE_NUMS = 1u << 2,      // onum
  PEACH_FONT_VARIANT_LINING_NUMS = 1u << 3,        // lnum
  PEACH_FONT_VARIANT_TABULAR_NUMS = 1u << 4,       // tnum
  PEACH_FONT_VARIANT_PROPORTIONAL_NUMS = 1u << 5,  // pnum
  // stylistic-one through stylistic-twenty are bits 6 to 25, ss01 to ss20
  PEACH_FONT_VARIANT_STYLISTIC_ONE = 1u << 6,
  PEACH_FONT_VARIANT_STYLISTIC_TWENTY = 1u << 25,
  PEACH_FONT_VARIANT_ORDINAL = 1u << 26,
  PEACH_FONT_VARIANT_SLASHED_ZERO = 1u << 27,
  PEACH_FONT_VARIANT_DIAGONAL_FRACTIONS = 1u << 28,
  PEACH_FONT_VARIANT_STACKED_FRACTIONS = 1u << 29,
} peach_font_variant;

#define PEACH_FONT_TAG(a, b, c, d) \
  ((uint32_t)(a) << 24 | (uint32_t)(b) << 16 | (uint32_t)(c) << 8 | (uint32_t)(d))

typedef struct peach_font_axis {
  uint32_t tag;  // PEACH_FONT_TAG('w','g','h','t')
  double value;
} peach_font_axis;

typedef struct peach_font_feature {
  uint32_t tag;  // PEACH_FONT_TAG('s','m','c','p')
  uint32_t value;
} peach_font_feature;

// an interned font request; equal requests share one id, so a host caches
// its platform font by id. 0 is never a descriptor.
typedef uint32_t peach_font;

// the request as React Native resolves it from the style, before any font
// is chosen: family is the fontFamily atom (0 for the system font), weight
// is 100 to 900 after Fabric's FontWeight parse (an unsupported value is
// 400), size is in points. axes are fontVariationSettings parsed as
// RCTParseFontVariationSettings does, sorted by tag, the last duplicate
// winning; an invalid string yields none. features follow variant in bit
// order.
typedef struct peach_font_descriptor {
  peach_atom family;
  uint32_t weight;
  uint32_t italic;
  double size;
  uint32_t variant;  // peach_font_variant bits
  uint32_t axis_count;
  const peach_font_axis* axes;
  uint32_t feature_count;
  const peach_font_feature* features;
} peach_font_descriptor;

// borrows the descriptor, which lives as long as the core
peach_status peach_font_read(peach_core* core, peach_font font, const peach_font_descriptor** out);

// a run of the record's string. a text run covers its bytes with one font
// and paint; an attachment run covers one U+FFFC (three bytes) and places
// the inline view `node`. lengths are NaN while unset, colors are
// unpremultiplied rgba in unit range with alpha 0 while unset. color already
// carries the Text's opacity.
typedef enum peach_text_run_kind {
  PEACH_TEXT_RUN_TEXT = 0,
  PEACH_TEXT_RUN_ATTACHMENT = 1,
} peach_text_run_kind;

typedef enum peach_text_decoration {
  PEACH_TEXT_DECORATION_UNDERLINE = 1u,
  PEACH_TEXT_DECORATION_LINE_THROUGH = 2u,
} peach_text_decoration;

typedef struct peach_text_run {
  uint32_t kind;  // peach_text_run_kind
  uint32_t start, end;  // utf-8 byte range in the record's string
  // the Text that authored the run, or the attached view
  peach_node node;
  // an attachment's inline view size from its own layout, before the
  // paragraph measures, as Fabric sizes its NSTextAttachment
  double attachment_size[2];
  peach_font font;
  float color[4];
  float background[4];
  double background_radius;
  double background_padding_x;
  double letter_spacing;
  double line_height;
  uint32_t decoration;        // peach_text_decoration bits
  uint32_t decoration_style;  // PEACH_ENUM_textDecorationStyle_*
  float decoration_color[4];
  float shadow_color[4];
  double shadow_offset[2];
  double shadow_radius;
  uint32_t transform;  // PEACH_ENUM_textTransform_*, which the shaper applies
  // the host scales size and line height by its content size multiplier
  // as RCTEffectiveFontSizeMultiplierFromTextAttributes does; the descriptor
  // keeps the authored size
  uint32_t allow_font_scaling;
  uint8_t dynamic_type_ramp;
  uint8_t font_size_specified;
  uint8_t font_smoothing;
  double max_font_size_multiplier;
} peach_text_run;

typedef enum peach_ellipsize_mode {
  PEACH_ELLIPSIZE_TAIL = 0,
  PEACH_ELLIPSIZE_HEAD = 1,
  PEACH_ELLIPSIZE_MIDDLE = 2,
  PEACH_ELLIPSIZE_CLIP = 3,
} peach_ellipsize_mode;

// how a measured paragraph reaches the pixel grid and places its baselines,
// per the renderer it imitates (native/text/metric_policy.h). DEFAULT is
// React Native's own renderer for the personality, Fabric on iOS and Android
// on Android; a record carries the resolved policy.
typedef enum peach_text_metrics {
  PEACH_TEXT_METRICS_DEFAULT = 0,
  PEACH_TEXT_METRICS_FABRIC = 1,
  PEACH_TEXT_METRICS_PAPER = 2,
  PEACH_TEXT_METRICS_UIKIT = 3,
  PEACH_TEXT_METRICS_SWIFTUI = 4,
  PEACH_TEXT_METRICS_ANDROID = 5,
} peach_text_metrics;

// a paragraph's props. text_align and writing_direction are the root
// Text's (PEACH_ENUM_textAlign_COUNT and PEACH_ENUM_writingDirection_auto
// while unset).
typedef struct peach_paragraph_props {
  uint32_t number_of_lines;  // 0 is unlimited
  uint32_t ellipsize_mode;   // peach_ellipsize_mode
  uint32_t adjusts_font_size_to_fit;
  double minimum_font_scale;
  uint32_t text_align;
  uint32_t writing_direction;
  uint32_t include_font_padding;
  uint32_t text_align_vertical;
  uint32_t metrics;  // peach_text_metrics
  uint32_t selectable;
} peach_paragraph_props;

// null clears the paragraph override and restores the node's default text inputs.
peach_status peach_txn_set_paragraph(peach_txn* txn, peach_node node, const peach_paragraph_props* props);

// a root Text and its nested Text children flattened in order. revision
// changes whenever anything that can move a glyph changes; paint_revision
// changes for paint (colors, decoration, shadow) and settled insets. an empty
// string keeps one zero-length run with the root Text's attributes, which
// the shaper measures as React Native measures its placeholder.
// content_insets are the root's settled padding plus border (top, right,
// bottom, left); border_insets give the border alone in the same order.
typedef struct peach_text_record {
  peach_node node;
  uint64_t revision;
  uint64_t paint_revision;
  const char* utf8;
  size_t len;
  const peach_text_run* runs;
  size_t run_count;
  peach_paragraph_props paragraph;
  double content_insets[4];
  double border_insets[4];
} peach_text_record;

// borrows the committed record of a root Text, valid until the next commit
peach_status peach_text_record_read(peach_core* core, peach_node node, const peach_text_record** out);

typedef enum peach_measure_mode {
  PEACH_MEASURE_UNDEFINED = 0,
  PEACH_MEASURE_EXACTLY = 1,
  PEACH_MEASURE_AT_MOST = 2,
} peach_measure_mode;

// a measure's answer: the size layout reserves, the first and last
// baselines from the top, the first line's ascender (Yoga's baseline, as
// ParagraphShadowNode::baseline returns lines[0].ascender), the line count, and a frame per attachment run
// (in run order) relative to the paragraph's origin.
typedef struct peach_text_layout {
  double width, height;
  double first_baseline, last_baseline;
  double first_line_ascender;
  uint32_t lines;
  peach_rect* attachments;  // the core provides room for every attachment run
  size_t attachment_count;
} peach_text_layout;

// the platform text engine, called on the core's thread during layout. the
// same host draws the paragraph at the frame layout settles. measure takes
// the content box Yoga offers inside content_insets, as React Native's measure
// function does, and is a pure function of (record revision, width, modes);
// the core caches it, so a paint_revision change alone never re-measures.
typedef struct peach_text_shaper {
  void* user;
  peach_status (*measure)(void* user, const peach_text_record* record, double width,
      peach_measure_mode width_mode, double height, peach_measure_mode height_mode,
      peach_text_layout* out);
  // the run and the utf8 byte offset of the character under a point, SIZE_MAX
  // for none. width and height are the settled content box and the point is
  // relative to its origin; the core routes the touch to runs[run].node
  peach_status (*hit)(void* user, const peach_text_record* record, double width, double height,
      double x, double y, size_t* run, size_t* offset);
  // the rects a utf-8 byte range's glyphs occupy, line by line in reading
  // order, relative to the content box: writes up to cap and sets count to
  // the total
  peach_status (*rects)(void* user, const peach_text_record* record, double width, double height,
      size_t start, size_t end, peach_rect* out, size_t cap, size_t* count);
} peach_text_shaper;

// the rects a utf-8 byte range of a root Text occupies in reading order, from
// its settled layout, relative to the root's border box with content_insets
// applied. an ellipsized range has the ellipsis's rect; an attachment run
// has its inline view's. writes up to cap and sets count to the total
peach_status peach_text_range_rects(peach_core* core, peach_node node, size_t start, size_t end,
    peach_rect* out, size_t cap, size_t* count);

typedef struct peach_text_point {
  peach_node node;
  // byte offset in the node's own UTF-8 text; SIZE_MAX follows its descendants
  size_t offset;
} peach_text_point;

// published on a root Text the host shaper failed to measure, which lays out
// empty; the payload is the shaper's status
#define PEACH_EVENT_TEXT_FAILED ((peach_event_type)7)
static inline peach_status peach_event_text_status(const peach_event* event) {
  peach_status status;
  __builtin_memcpy(&status, &event->data, sizeof status);
  return status;
}

// replaces the painter's own shaper; set it before the first commit
peach_status peach_core_set_text_shaper(peach_core* core, const peach_text_shaper* shaper);

// a font the host registered. a registration under a family re-measures only
// the paragraphs whose runs use that family.
peach_status peach_core_font_registered(peach_core* core, peach_atom family);
// re-measures every paragraph, as after a content size category change
peach_status peach_core_text_invalidate(peach_core* core);

#ifdef __cplusplus
}
#endif
#endif
