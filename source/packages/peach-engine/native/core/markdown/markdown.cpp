// off the paint path: compiled for size in every build, as the gpu builds already are (the cpu build is -O3)
#pragma clang attribute push (__attribute__((minsize)), apply_to = function)
#include "parser.h"
#include "presentation.h"
#include "../peach_core_list.h"
#include "../style/peach_core_closure_fields.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstring>
#include <new>
#include <span>

#ifdef __APPLE__
#include <TargetConditionals.h>
#endif

static_assert(offsetof(peach_markdown_presentation, marker) == 64);

using namespace peach::markdown;

namespace {
struct Mounted {
  Block block;
  uint64_t key = 0, presentation = 0;
  uint32_t container = PEACH_MARKDOWN_PARAGRAPH;
  // a table's scroll holds `track`, which holds the grid; the document's side inset pads it
  peach_node node = 0, content = 0, marker = 0, row = 0, scroll = 0, track = 0;
  std::vector<peach_node> runs;
  // html mode: each run's enclosing inline elements, outermost first
  std::vector<std::vector<peach_node>> frames;
  BlockType preceding;
  bool checked = false;
};
constexpr uint32_t kRowsInGroupBits = 4;
constexpr size_t kGroupLevels = 7;
constexpr double kBodyLineHeight = 23.0;
using Groups = std::array<std::vector<peach_node>, kGroupLevels>;
using GroupSizes = std::array<size_t, kGroupLevels>;
struct RowPlacement {
  peach_node parent, before = 0;
  BlockType preceding{};
};
using Styles = std::vector<peach_style_entry>;
void number(Styles& styles, uint32_t field, double value, uint32_t unit = PEACH_STYLE_NUMBER) {
  styles.push_back({field, unit, {value, 0, 0, 0}});
}
void color(Styles& styles, uint32_t field, const float* rgba) {
  styles.push_back({field, PEACH_STYLE_NUMBER, {rgba[0], rgba[1], rgba[2], rgba[3]}});
}
void text(Styles& styles, uint32_t field, std::string_view value) {
  const size_t at = styles.size();
  styles.resize(at + 1 + (value.size() + sizeof(peach_style_entry) - 1) / sizeof(peach_style_entry));
  styles[at] = {field, PEACH_STYLE_TEXT, {double(value.size()), 0, 0, 0}};
  std::memcpy(styles.data() + at + 1, value.data(), value.size());
}
peach_status setStyle(peach_txn* txn, peach_node node, const Styles& styles) {
  return peach_txn_set_style(txn, node, reinterpret_cast<const uint8_t*>(styles.data()), styles.size() * sizeof(peach_style_entry));
}
bool gallery(const Block& b) { return b.kind == PEACH_MARKDOWN_IMAGE && b.runs.size() > 1; }
bool floating(const Run& r) { return r.image && r.align; }
// a paragraph wrapping a floated image is a css block holding the image and its text
bool floated(const Block& b) {
  return b.kind == PEACH_MARKDOWN_PARAGRAPH && std::any_of(b.runs.begin(), b.runs.end(), floating);
}
bool tableCell(const Block& b) { return b.kind == PEACH_MARKDOWN_TABLE_CELL; }
// a table is a content-sized grid inside a sideways scroll
peach_node frame(const Mounted& m, const Block& b) { return b.kind == PEACH_MARKDOWN_TABLE && m.scroll ? m.scroll : m.node; }
bool textual(const Block& b) {
  return b.kind == PEACH_MARKDOWN_PARAGRAPH || b.kind == PEACH_MARKDOWN_HEADING ||
      b.kind == PEACH_MARKDOWN_CODE_LINE || b.kind == PEACH_MARKDOWN_TABLE_CELL;
}
std::string visibleText(const Mounted& m) {
  std::string text;
  for (const auto& run : m.block.runs) text += run.image ? "\xef\xbf\xbc" : run.text;
  return text;
}
size_t utf16Length(std::string_view text) {
  size_t length = 0;
  for (const unsigned char c : text)
    if ((c & 0xc0) != 0x80) length += c >= 0xf0 ? 2 : 1;
  return length;
}
size_t byteAtUtf16(std::string_view text, size_t offset) {
  size_t units = 0, at = 0;
  while (at < text.size() && units < offset) {
    const auto c = static_cast<unsigned char>(text[at]);
    units += c >= 0xf0 ? 2 : 1;
    at += c >= 0xf0 ? 4 : c >= 0xe0 ? 3 : c >= 0xc0 ? 2 : 1;
  }
  return at;
}
peach_status releaseFrames(peach_txn* txn, const std::vector<peach_node>& frames) {
  for (auto node : frames) if (auto status = peach_txn_release(txn, node)) return status;
  return PEACH_OK;
}
peach_status release(peach_txn* txn, const Mounted& m) {
  if (!m.node) return PEACH_OK;
  for (auto node : m.runs) if (auto status = peach_txn_release(txn, node)) return status;
  for (const auto& frames : m.frames) if (auto status = releaseFrames(txn, frames)) return status;
  if (m.marker) if (auto status = peach_txn_release(txn, m.marker)) return status;
  if (m.content != m.node) if (auto status = peach_txn_release(txn, m.content)) return status;
  if (m.track) if (auto status = peach_txn_release(txn, m.track)) return status;
  if (m.scroll) if (auto status = peach_txn_release(txn, m.scroll)) return status;
  if (auto status = peach_txn_release(txn, m.node)) return status;
  return m.row ? peach_txn_release(txn, m.row) : PEACH_OK;
}
bool validOptions(const peach_markdown_options& o) {
  if (o.element) return true;
  for (auto value : {o.font_size, o.code_font_size, o.inline_image_size, o.image_height})
    if (!std::isfinite(value) || value <= 0) return false;
  if (o.font_size > 128 || o.code_font_size > 256) return false;
  if (!o.code_font_family || !o.code_font_family_len ||
      utf8Prefix({o.code_font_family, o.code_font_family_len}) != o.code_font_family_len) return false;
  if (!std::isfinite(o.block_spacing) || o.block_spacing < 0) return false;
  for (auto rgba : {o.foreground, o.background, o.link, o.code_background})
    for (size_t i = 0; i < 4; ++i) if (!std::isfinite(rgba[i]) || rgba[i] < 0 || rgba[i] > 1) return false;
  return true;
}
}

struct peach_markdown {
  peach_core* core;
  peach_surface surface;
  peach_node root = 0;
  peach_markdown_options options;
  std::string codeFamily;
  std::string source, pending;
  std::string taskText;
  Framer framer;
  bool cr = false;
  std::vector<Mounted> sealed, tail;
  Groups groups;
  uint64_t nextKey = 0, nextPresentation = 0;
  size_t sealedSourceLength = 0;
  uint32_t sealedRows = 0;
  BlockType lastSealed;
  bool streaming = true;
  bool virtualized = false;
  bool spaceBetweenBlocks = false;
  double estimate = 80, lead = 2;
  uint32_t first = 0, end = 0, followEnd = 0;
  uint32_t configuredCount = 0;
  bool listDirty = true;
  peach_markdown_stats stats{};
};

namespace {
GroupSizes groupsNeeded(uint32_t rows) {
  GroupSizes sizes{};
  for (size_t level = 0; level < sizes.size(); ++level)
    sizes[level] = rows ? (rows - 1) >> ((level + 1) * kRowsInGroupBits) : 0;
  return sizes;
}

void retainGroups(Groups& groups, const GroupSizes& sizes) {
  for (size_t level = 0; level < groups.size(); ++level) groups[level].resize(sizes[level]);
}

peach_status releaseGroups(peach_txn* txn, const Groups& groups, const GroupSizes& sizes) {
  for (size_t level = 0; level < groups.size(); ++level)
    for (size_t index = sizes[level]; index < groups[level].size(); ++index)
      if (auto status = peach_txn_release(txn, groups[level][index])) return status;
  return PEACH_OK;
}

peach_status placeRow(peach_markdown& d, peach_txn* txn, uint32_t row, RowPlacement& placement) {
  if (row < (1u << kRowsInGroupBits)) {
    if (!d.groups.front().empty()) placement.before = d.groups.front().front();
    return PEACH_OK;
  }
  // larger groups only contain newly appended rows, so sealed rows never move.
  for (size_t level = d.groups.size(); level > 0; --level) {
    const uint32_t group = row >> (level * kRowsInGroupBits);
    if (!group) continue;
    auto& nodes = d.groups[level - 1];
    if (group > nodes.size()) {
      peach_node node;
      if (auto status = peach_txn_create(txn, PEACH_NODE_BOX, &node)) return status;
      if (auto status = peach_txn_insert(txn, placement.parent, node, 0)) return status;
      nodes.push_back(node);
    }
    placement.parent = nodes[group - 1];
  }
  return PEACH_OK;
}

Styles markerStyle(uint32_t detail, const peach_markdown_options& o) {
  Styles marker;
  number(marker, PEACH_FIELD_userSelect, PEACH_ENUM_userSelect_none);
  number(marker, PEACH_FIELD_fontSize, o.font_size);
  number(marker, PEACH_FIELD_lineHeight, o.font_size * (kBodyLineHeight / 17.0));
  color(marker, PEACH_FIELD_color, o.foreground);
  number(marker, PEACH_FIELD_flexShrink, 0);
  if (detail >= 0xfffffffeu) {
    number(marker, PEACH_FIELD_width, 0, PEACH_STYLE_UNSET);
    number(marker, PEACH_FIELD_minWidth, 22, PEACH_STYLE_POINT);
    number(marker, PEACH_FIELD_paddingRight, 4, PEACH_STYLE_POINT);
  } else if (detail > 0) {
    number(marker, PEACH_FIELD_width, 0, PEACH_STYLE_UNSET);
    number(marker, PEACH_FIELD_minWidth, 20, PEACH_STYLE_POINT);
    number(marker, PEACH_FIELD_paddingRight, 6, PEACH_STYLE_POINT);
  } else {
    number(marker, PEACH_FIELD_width, 17, PEACH_STYLE_POINT);
    number(marker, PEACH_FIELD_minWidth, 0, PEACH_STYLE_UNSET);
    number(marker, PEACH_FIELD_paddingRight, 0, PEACH_STYLE_UNSET);
  }
  return marker;
}

double blockGap(const peach_markdown_options& o, uint32_t kind) {
  if (kind == UINT32_MAX) return 0;
  return kind == PEACH_MARKDOWN_HEADING ? o.block_spacing * (8.0 / 14.0) : o.block_spacing;
}

Styles blockStyle(const Block& b, const peach_markdown_options& o, bool quoted, bool leadingGap) {
  Styles s;
  float muted[4];
  for (size_t i = 0; i < 3; ++i) muted[i] = o.foreground[i] * 0.68f + o.code_background[i] * 0.32f;
  muted[3] = o.foreground[3];
  float border[4];
  for (size_t i = 0; i < 3; ++i) border[i] = o.foreground[i] * 0.2f + o.code_background[i] * 0.8f;
  border[3] = o.foreground[3];
  if (b.parent < 0 && !leadingGap)
    number(s, PEACH_FIELD_marginBottom, blockGap(o, b.kind), PEACH_STYLE_POINT);
  if (textual(b)) {
    color(s, PEACH_FIELD_color, quoted ? muted : o.foreground);
    number(s, PEACH_FIELD_fontSize, b.kind == PEACH_MARKDOWN_CODE_LINE ? o.code_font_size : o.font_size);
    number(s, PEACH_FIELD_lineHeight, b.kind == PEACH_MARKDOWN_CODE_LINE ? o.code_font_size * 1.4 : o.font_size * (kBodyLineHeight / 17.0));
    if (b.kind == PEACH_MARKDOWN_HEADING) {
      static constexpr double sizes[] = {17, 24, 21, 19, 17, 17, 15};
      static constexpr double heights[] = {kBodyLineHeight, 30, 27, 24, kBodyLineHeight, kBodyLineHeight, 20};
      number(s, PEACH_FIELD_fontSize, o.font_size * sizes[b.detail] / 17.0);
      number(s, PEACH_FIELD_lineHeight, o.font_size * heights[b.detail] / 17.0);
      number(s, PEACH_FIELD_fontWeight, 700);
    }
    if (b.kind == PEACH_MARKDOWN_CODE_LINE) {
      text(s, PEACH_FIELD_fontFamily, {o.code_font_family, o.code_font_family_len});
      number(s, PEACH_FIELD_whiteSpace, PEACH_ENUM_whiteSpace_pre);
      number(s, PEACH_FIELD_alignSelf, PEACH_ENUM_alignSelf_flex_start);
    }
    if (b.kind == PEACH_MARKDOWN_TABLE_CELL) {
      number(s, PEACH_FIELD_minWidth, 60, PEACH_STYLE_POINT);
      number(s, PEACH_FIELD_maxWidth, 316, PEACH_STYLE_POINT);
      number(s, PEACH_FIELD_borderRightWidth, 1);
      number(s, PEACH_FIELD_borderBottomWidth, 1);
      color(s, PEACH_FIELD_borderColor, border);
      number(s, PEACH_FIELD_fontSize, o.font_size * (15.0 / 17.0));
      number(s, PEACH_FIELD_lineHeight, o.font_size * (20.0 / 17.0));
      number(s, PEACH_FIELD_paddingHorizontal, 10, PEACH_STYLE_POINT);
      number(s, PEACH_FIELD_paddingVertical, 6, PEACH_STYLE_POINT);
      if (b.detail & 0x100) {
        number(s, PEACH_FIELD_fontWeight, 700);
        color(s, PEACH_FIELD_backgroundColor, o.code_background);
      }
      const auto align = b.detail & 0xff;
      if (align == 2) number(s, PEACH_FIELD_textAlign, PEACH_ENUM_textAlign_center);
      if (align == 3) number(s, PEACH_FIELD_textAlign, PEACH_ENUM_textAlign_right);
    }
  }
  if (b.kind == PEACH_MARKDOWN_CODE) {
    color(s, PEACH_FIELD_backgroundColor, o.code_background);
    number(s, PEACH_FIELD_borderRadius, 8);
  }
  if (b.kind == PEACH_MARKDOWN_LIST) {
    number(s, PEACH_FIELD_rowGap, 6, PEACH_STYLE_POINT);
    if (b.parent < 0) number(s, PEACH_FIELD_marginLeft, 2, PEACH_STYLE_POINT);
  }
  if (b.kind == PEACH_MARKDOWN_ITEM) number(s, PEACH_FIELD_flexDirection, PEACH_ENUM_flexDirection_row);
  // consecutive images share the width, three at most to a line
  if (gallery(b)) {
    number(s, PEACH_FIELD_flexDirection, PEACH_ENUM_flexDirection_row);
    number(s, PEACH_FIELD_flexWrap, PEACH_ENUM_flexWrap_wrap);
    number(s, PEACH_FIELD_columnGap, 8, PEACH_STYLE_POINT);
    number(s, PEACH_FIELD_rowGap, 8, PEACH_STYLE_POINT);
  }
  if (b.kind == PEACH_MARKDOWN_TABLE_ROW || b.kind == PEACH_MARKDOWN_TABLE_SECTION)
    number(s, PEACH_FIELD_display, PEACH_ENUM_display_contents);
  if (b.kind == PEACH_MARKDOWN_TABLE) {
    number(s, PEACH_FIELD_display, PEACH_ENUM_display_grid);
    text(s, PEACH_FIELD_gridTemplateColumns, "repeat(" + std::to_string(b.detail) + ", auto)");
    number(s, PEACH_FIELD_flexShrink, 0);
    number(s, PEACH_FIELD_alignSelf, PEACH_ENUM_alignSelf_flex_start);
    number(s, PEACH_FIELD_borderTopWidth, 1);
    number(s, PEACH_FIELD_borderLeftWidth, 1);
    color(s, PEACH_FIELD_borderColor, border);
    number(s, PEACH_FIELD_borderRadius, 8);
    number(s, PEACH_FIELD_overflow, PEACH_ENUM_overflow_hidden);
  }
  if (b.kind == PEACH_MARKDOWN_QUOTE) {
    color(s, PEACH_FIELD_color, muted);
    number(s, PEACH_FIELD_borderLeftWidth, 2.5);
    color(s, PEACH_FIELD_borderLeftColor, border);
    number(s, PEACH_FIELD_paddingLeft, 12, PEACH_STYLE_POINT);
    number(s, PEACH_FIELD_rowGap, o.block_spacing, PEACH_STYLE_POINT);
  }
  if (b.kind == PEACH_MARKDOWN_RULE) {
    number(s, PEACH_FIELD_height, 1, PEACH_STYLE_POINT);
    color(s, PEACH_FIELD_backgroundColor, o.foreground);
    number(s, PEACH_FIELD_opacity, 0.2);
  }
  return s;
}

Styles runStyle(const Run& r, const peach_markdown_options& o, const Block& b, bool wraps, bool keep) {
  Styles s;
  const uint32_t kind = b.kind;
  if (wraps && floating(r)) {
    const bool right = r.align == PEACH_MARKDOWN_FLOAT_RIGHT;
    number(s, PEACH_FIELD_width, r.widthUnit ? r.width : o.image_height * 0.75, r.widthUnit ? r.widthUnit : PEACH_STYLE_POINT);
    number(s, PEACH_FIELD_aspectRatio, 1);
    number(s, PEACH_FIELD_float, right ? PEACH_ENUM_float_right : PEACH_ENUM_float_left);
    number(s, right ? PEACH_FIELD_marginLeft : PEACH_FIELD_marginRight, 12, PEACH_STYLE_POINT);
    number(s, PEACH_FIELD_marginBottom, 4, PEACH_STYLE_POINT);
    number(s, PEACH_FIELD_maxWidth, 100, PEACH_STYLE_PERCENT);
    return s;
  }
  if (r.image) {
    const bool block = kind == PEACH_MARKDOWN_IMAGE;
    if (!block) number(s, PEACH_FIELD_width, o.inline_image_size, PEACH_STYLE_POINT);
    if (gallery(b)) {
      number(s, PEACH_FIELD_flexGrow, 1);
      number(s, PEACH_FIELD_flexShrink, 1);
      number(s, PEACH_FIELD_flexBasis, 0, PEACH_STYLE_POINT);
      number(s, PEACH_FIELD_minWidth, 30, PEACH_STYLE_PERCENT);
    }
    number(s, PEACH_FIELD_height, block ? o.image_height : o.inline_image_size, PEACH_STYLE_POINT);
    if (wraps) number(s, PEACH_FIELD_display, PEACH_ENUM_display_inline_block);
    return s;
  }
  const bool link = r.format & Link;
  const bool code = r.format & Code;
  const bool codePill = code && kind != PEACH_MARKDOWN_CODE_LINE;
  const auto numberOrUnset = [&](uint32_t field, bool authored, double value, uint32_t unit = PEACH_STYLE_NUMBER) {
    if (authored) number(s, field, value, unit);
    else if (keep) number(s, field, 0, PEACH_STYLE_UNSET);
  };
  numberOrUnset(PEACH_FIELD_fontWeight, r.format & Bold, 700);
  numberOrUnset(PEACH_FIELD_fontStyle, r.format & Italic, PEACH_ENUM_fontStyle_italic);
  const auto decoration = link ? PEACH_ENUM_textDecorationLine_underline :
      r.format & Strike ? PEACH_ENUM_textDecorationLine_line_through : PEACH_ENUM_textDecorationLine_none;
  number(s, PEACH_FIELD_textDecorationLine, decoration);
  if (code) text(s, PEACH_FIELD_fontFamily, {o.code_font_family, o.code_font_family_len});
  else if (keep) number(s, PEACH_FIELD_fontFamily, 0, PEACH_STYLE_UNSET);
  static constexpr float clear[4] = {0, 0, 0, 0};
  color(s, PEACH_FIELD_backgroundColor, codePill ? o.code_background : clear);
  numberOrUnset(PEACH_FIELD_borderRadius, codePill, 5);
  numberOrUnset(PEACH_FIELD_paddingHorizontal, codePill, 3, PEACH_STYLE_POINT);
  numberOrUnset(PEACH_FIELD_fontSize, codePill, o.font_size * (15.0 / 17.0));
  // Adaptive Light / Dark 13-scope palette matching One's Zed/GitHub theme
  static constexpr uint32_t kLightHex[] = {
      0x24292f, 0xcf222e, 0x0a3069, 0x0550ae, 0x6e7781, 0x6639ba, 0x0550ae,
      0x116329, 0x116329, 0x0550ae, 0xcf222e, 0x57606a, 0x116329, 0xcf222e,
  };
  static constexpr uint32_t kDarkHex[] = {
      0xe6edf3, 0xff7b72, 0xa5d6ff, 0x79c0ff, 0x8b949e, 0xd2a8ff, 0xffa657,
      0x7ee787, 0x7ee787, 0x79c0ff, 0xff7b72, 0x8b949e, 0x7ee787, 0xffa198,
  };
  constexpr uint32_t kTokenCount = sizeof(kLightHex) / sizeof(kLightHex[0]);
  if (r.token && r.token < kTokenCount) {
    const uint32_t hex = (o.foreground[0] > 0.5f ? kDarkHex : kLightHex)[r.token];
    const float rgba[4] = {((hex >> 16) & 0xff) / 255.0f, ((hex >> 8) & 0xff) / 255.0f,
        (hex & 0xff) / 255.0f, 1.0f};
    color(s, PEACH_FIELD_color, rgba);
  } else if (link) {
    color(s, PEACH_FIELD_color, o.link);
  } else if (keep) {
    number(s, PEACH_FIELD_color, 0, PEACH_STYLE_UNSET);
  }
  return s;
}

// html mode: the element a browser builds for each block, and the inline elements around a run
peach_status element(const peach_markdown& d, peach_txn* txn, peach_node node, uint32_t kind,
    uint32_t detail = 0, std::string_view text = {}, const Run* run = nullptr) {
  peach_markdown_element e{kind, detail, text.data(), text.size(), run ? run->widthUnit : 0, run ? run->width : 0};
  return d.options.element(d.options.element_context, txn, node, &e);
}
peach_markdown_element_kind blockElement(const Block& b) {
  switch (b.kind) {
    case PEACH_MARKDOWN_HEADING: return PEACH_MARKDOWN_ELEMENT_HEADING;
    case PEACH_MARKDOWN_QUOTE: return PEACH_MARKDOWN_ELEMENT_BLOCKQUOTE;
    case PEACH_MARKDOWN_LIST: return b.detail ? PEACH_MARKDOWN_ELEMENT_OL : PEACH_MARKDOWN_ELEMENT_UL;
    case PEACH_MARKDOWN_ITEM: return PEACH_MARKDOWN_ELEMENT_LI;
    case PEACH_MARKDOWN_CODE: return PEACH_MARKDOWN_ELEMENT_PRE;
    case PEACH_MARKDOWN_CODE_LINE: return PEACH_MARKDOWN_ELEMENT_CODE_LINE;
    case PEACH_MARKDOWN_RULE: return PEACH_MARKDOWN_ELEMENT_HR;
    case PEACH_MARKDOWN_TABLE: return PEACH_MARKDOWN_ELEMENT_TABLE_SCROLL;
    case PEACH_MARKDOWN_TABLE_SECTION: return b.detail ? PEACH_MARKDOWN_ELEMENT_TBODY : PEACH_MARKDOWN_ELEMENT_THEAD;
    case PEACH_MARKDOWN_TABLE_ROW: return PEACH_MARKDOWN_ELEMENT_TR;
    case PEACH_MARKDOWN_TABLE_CELL: return b.detail & 0x100 ? PEACH_MARKDOWN_ELEMENT_TH : PEACH_MARKDOWN_ELEMENT_TD;
    case PEACH_MARKDOWN_IMAGE: return PEACH_MARKDOWN_ELEMENT_IMAGES;
    default: return PEACH_MARKDOWN_ELEMENT_P;
  }
}
uint32_t blockElementDetail(const Block& b) {
  if (b.kind == PEACH_MARKDOWN_HEADING || b.kind == PEACH_MARKDOWN_LIST) return b.detail;
  if (b.kind == PEACH_MARKDOWN_TABLE_CELL) return b.detail & 0xff;
  return 0;
}
// a run's inline elements, outermost first, as the web markup nests them
std::vector<uint32_t> runElements(const Run& r, const Block& b) {
  std::vector<uint32_t> kinds;
  if (r.image) {
    kinds.push_back(PEACH_MARKDOWN_ELEMENT_IMAGE_FRAME);
    return kinds;
  }
  if (r.format & Link) kinds.push_back(PEACH_MARKDOWN_ELEMENT_A);
  if (r.format & Strike) kinds.push_back(PEACH_MARKDOWN_ELEMENT_DEL);
  if (r.format & Bold) kinds.push_back(PEACH_MARKDOWN_ELEMENT_STRONG);
  if (r.format & Italic) kinds.push_back(PEACH_MARKDOWN_ELEMENT_EM);
  if (b.kind == PEACH_MARKDOWN_CODE_LINE) {
    if (r.token) kinds.push_back(PEACH_MARKDOWN_ELEMENT_TOKEN);
  } else if (r.format & Code) {
    kinds.push_back(PEACH_MARKDOWN_ELEMENT_CODE);
  }
  return kinds;
}
uint32_t runElementDetail(uint32_t kind, const Run& r) {
  if (kind == PEACH_MARKDOWN_ELEMENT_TOKEN) return r.token;
  if (kind == PEACH_MARKDOWN_ELEMENT_IMAGE_FRAME) return r.align;
  return 0;
}

peach_status mount(peach_markdown& d, peach_txn* txn, RowPlacement placement, std::span<Block> blocks,
    std::span<const Mounted> previous, std::span<Mounted> next,
    std::vector<peach_resource>& resources, uint64_t& writes, bool active = true, bool reorder = false) {
#if defined(__APPLE__) && TARGET_OS_IOS
  constexpr bool nativeLinks = true;
#else
  constexpr bool nativeLinks = false;
#endif
  const bool html = d.options.element != nullptr;
  for (size_t i = 0; i < blocks.size(); ++i) {
    auto& b = blocks[i];
    const bool wraps = floated(b);
    const bool code = b.kind == PEACH_MARKDOWN_CODE;
    const auto* old = i < previous.size() ? &previous[i] : nullptr;
    // html: a later line of code starts with its line break, so lines before it never change
    const bool laterLine = html && b.kind == PEACH_MARKDOWN_CODE_LINE && i > 0 &&
        blocks[i - 1].kind == PEACH_MARKDOWN_CODE_LINE;
    const bool reuse = active && old && old->node && old->block.parent == b.parent && old->block.kind == b.kind &&
        gallery(old->block) == gallery(b) && floated(old->block) == wraps &&
        (b.parent < 0 || next[b.parent].node == previous[b.parent].node) &&
        (!html || (b.kind == PEACH_MARKDOWN_ITEM ? (old->block.detail >= 0xfffffffeu) == (b.detail >= 0xfffffffeu)
                                                 : bool(old->marker) == laterLine));
    auto& m = next[i];
    m.key = old ? old->key : ++d.nextKey;
    if (old) m.preceding = old->preceding;
    if (!active) {
      m.block = std::move(b);
      m.checked = old && old->block.detail == m.block.detail ? old->checked : m.block.detail == 0xffffffffu;
      continue;
    }
    if (reuse) {
      m.presentation = old->presentation;
      m.node = old->node;
      m.content = old->content;
      m.marker = old->marker;
      m.row = old->row;
      m.scroll = old->scroll;
      m.track = old->track;
      m.runs = old->runs;
      m.frames = old->frames;
    } else if (html) {
      if (auto status = peach_txn_create(txn, PEACH_NODE_BOX, &m.node)) return status;
      m.content = m.node;
      if (b.kind == PEACH_MARKDOWN_TABLE || code) {
        if (auto status = peach_txn_create(txn, PEACH_NODE_BOX, &m.content)) return status;
        if (auto status = peach_txn_insert(txn, m.node, m.content, 0)) return status;
        if (auto status = element(d, txn, m.content, code ? PEACH_MARKDOWN_ELEMENT_CODE_BLOCK : PEACH_MARKDOWN_ELEMENT_TABLE,
                0, code ? std::string_view(b.language) : std::string_view())) return status;
      }
      if (b.kind == PEACH_MARKDOWN_ITEM && b.detail >= 0xfffffffeu) {
        if (auto status = peach_txn_create(txn, PEACH_NODE_BOX, &m.marker)) return status;
        if (auto status = peach_txn_insert(txn, m.node, m.marker, 0)) return status;
      } else if (laterLine) {
        if (auto status = peach_txn_create(txn, PEACH_NODE_TEXT, &m.marker)) return status;
        if (auto status = peach_txn_insert(txn, m.node, m.marker, 0)) return status;
        if (auto status = element(d, txn, m.marker, PEACH_MARKDOWN_ELEMENT_TEXT)) return status;
        if (auto status = peach_txn_set_text(txn, m.marker, "\n", 1)) return status;
      }
    } else {
      if (auto status = peach_txn_create(txn, textual(b) && !wraps && !tableCell(b) ? PEACH_NODE_TEXT : PEACH_NODE_BOX, &m.node))
        return status;
      if (b.kind == PEACH_MARKDOWN_TABLE || code) {
        if (auto status = peach_txn_create(txn, PEACH_NODE_SCROLL, &m.scroll)) return status;
        peach_scroll_props scroll{};
        scroll.flags = PEACH_SCROLL_HORIZONTAL;
        if (auto status = peach_txn_set_scroll(txn, m.scroll, &scroll)) return status;
        Styles row;
        number(row, PEACH_FIELD_flexDirection, PEACH_ENUM_flexDirection_row);
        number(row, PEACH_FIELD_overflow, PEACH_ENUM_overflow_scroll);
        if (auto status = setStyle(txn, m.scroll, row)) return status;
        if (b.kind == PEACH_MARKDOWN_TABLE) {
          if (auto status = peach_txn_create(txn, PEACH_NODE_BOX, &m.track)) return status;
          Styles track;
          number(track, PEACH_FIELD_flexDirection, PEACH_ENUM_flexDirection_row);
          number(track, PEACH_FIELD_flexShrink, 0);
          if (auto status = setStyle(txn, m.track, track)) return status;
          if (auto status = peach_txn_insert(txn, m.scroll, m.track, 0)) return status;
          if (auto status = peach_txn_insert(txn, m.track, m.node, 0)) return status;
        }
      }
    }
    m.checked = old && old->block.detail == b.detail ? old->checked : b.detail == 0xffffffffu;
    reorder |= !reuse;
    if (d.virtualized && b.parent < 0 && (!m.row || reorder)) {
      if (!m.row) if (auto status = peach_txn_create(txn, PEACH_NODE_BOX, &m.row)) return status;
      if (auto status = peach_txn_insert(txn, placement.parent, m.row, placement.before)) return status;
      if (auto status = peach_txn_insert(txn, m.row, frame(m, b), 0)) return status;
    } else if (reorder) {
      const auto target = b.parent < 0 ? placement : RowPlacement{next[b.parent].content};
      if (auto status = peach_txn_insert(txn, target.parent, frame(m, b), target.before)) return status;
    }
    if (!reuse && !html) {
      m.content = m.node;
      if (tableCell(b)) {
        if (auto status = peach_txn_create(txn, PEACH_NODE_TEXT, &m.content)) return status;
        if (auto status = peach_txn_insert(txn, m.node, m.content, 0)) return status;
      }
      if (b.kind == PEACH_MARKDOWN_ITEM) {
        if (auto status = peach_txn_create(txn, PEACH_NODE_TEXT, &m.marker)) return status;
        if (auto status = peach_txn_create(txn, PEACH_NODE_BOX, &m.content)) return status;
        if (auto status = peach_txn_insert(txn, m.node, m.marker, 0)) return status;
        if (auto status = peach_txn_insert(txn, m.node, m.content, 0)) return status;
        Styles content;
        number(content, PEACH_FIELD_flex, 1);
        number(content, PEACH_FIELD_flexShrink, 1);
        number(content, PEACH_FIELD_rowGap, 6, PEACH_STYLE_POINT);
        if (auto status = setStyle(txn, m.content, content)) return status;
      }
      if (code) {
        if (auto status = peach_txn_create(txn, PEACH_NODE_BOX, &m.content)) return status;
        if (auto status = peach_txn_insert(txn, m.node, m.scroll, 0)) return status;
        if (auto status = peach_txn_insert(txn, m.scroll, m.content, 0)) return status;
        Styles row;
        number(row, PEACH_FIELD_flexShrink, 0);
        number(row, PEACH_FIELD_padding, 12, PEACH_STYLE_POINT);
        if (auto status = setStyle(txn, m.content, row)) return status;
      }
    }
    bool quoted = b.kind == PEACH_MARKDOWN_QUOTE;
    m.container = PEACH_MARKDOWN_PARAGRAPH;
    for (int ancestor = b.parent; ancestor >= 0; ancestor = next[ancestor].block.parent) {
      const auto kind = next[ancestor].block.kind;
      quoted |= kind == PEACH_MARKDOWN_QUOTE;
      if (m.container == PEACH_MARKDOWN_PARAGRAPH && (kind == PEACH_MARKDOWN_QUOTE || kind == PEACH_MARKDOWN_LIST))
        m.container = kind;
    }
    const bool leadingGap = d.spaceBetweenBlocks && b.parent < 0;
    const bool styleChanged = !reuse || b.detail != old->block.detail || m.container != old->container ||
        (leadingGap && old->preceding.kind != placement.preceding.kind);
    bool presentationChanged = styleChanged || b.runs.size() != old->runs.size();
    if (styleChanged && html) {
      if (auto status = element(d, txn, m.node, blockElement(b), blockElementDetail(b))) return status;
      if (b.kind == PEACH_MARKDOWN_ITEM && m.marker)
        if (auto status = element(d, txn, m.marker, PEACH_MARKDOWN_ELEMENT_TASK, m.checked)) return status;
      ++writes;
    } else if (styleChanged) {
      auto style = blockStyle(b, d.options, quoted, leadingGap);
      if (leadingGap) {
        const auto gap = blockGap(d.options, placement.preceding.kind);
        if (b.kind == PEACH_MARKDOWN_TABLE) {
          Styles margin;
          number(margin, PEACH_FIELD_marginTop, gap, PEACH_STYLE_POINT);
          if (auto status = setStyle(txn, m.scroll, margin)) return status;
        } else {
          number(style, PEACH_FIELD_marginTop, gap, PEACH_STYLE_POINT);
        }
      }
      if (tableCell(b)) {
        Styles text;
        for (const auto& entry : style)
          if (entry.field == PEACH_FIELD_color || entry.field == PEACH_FIELD_fontSize ||
              entry.field == PEACH_FIELD_lineHeight || entry.field == PEACH_FIELD_fontWeight ||
              entry.field == PEACH_FIELD_textAlign)
            text.push_back(entry);
        if (auto status = setStyle(txn, m.content, text)) return status;
      }
      if (wraps) number(style, PEACH_FIELD_display, PEACH_ENUM_display_flow_root);
      if (auto status = setStyle(txn, m.node, style)) return status;
      if (b.kind == PEACH_MARKDOWN_ITEM) {
        if (auto status = setStyle(txn, m.marker, markerStyle(b.detail, d.options))) return status;
        const std::string marker = b.detail >= 0xfffffffeu ? (m.checked ? "\xe2\x98\x91" : "\xe2\x98\x90") :
            b.detail ? std::to_string(b.detail) + "." : "\xe2\x80\xa2";
        if (auto status = peach_txn_set_text(txn, m.marker, marker.data(), marker.size())) return status;
      }
      ++writes;
    }
    if (!reuse || b.runs != old->block.runs) {
      bool reorderRuns = false;
      for (size_t r = 0; r < b.runs.size(); ++r) {
        const auto& run = b.runs[r];
        const bool keep = reuse && r < old->runs.size() && old->block.runs[r].image == run.image &&
            old->block.runs[r].align == run.align &&
            ((!run.image && !nativeLinks && !(html && (run.format & Link))) || old->block.runs[r].target == run.target) &&
            (!html || (old->block.runs[r].format == run.format && old->block.runs[r].token == run.token));
        peach_node node;
        std::vector<peach_node> frames;
        if (keep) {
          node = old->runs[r];
          if (html) frames = old->frames[r];
        } else {
          if (auto status = peach_txn_create(txn, run.image ? PEACH_NODE_IMAGE : PEACH_NODE_TEXT, &node)) return status;
          if (html) {
            for (const auto kind : runElements(run, b)) {
              peach_node frame;
              if (auto status = peach_txn_create(txn, PEACH_NODE_BOX, &frame)) return status;
              if (!frames.empty())
                if (auto status = peach_txn_insert(txn, frames.back(), frame, 0)) return status;
              if (auto status = element(d, txn, frame, kind, runElementDetail(kind, run), run.target, &run)) return status;
              frames.push_back(frame);
            }
            if (!frames.empty())
              if (auto status = peach_txn_insert(txn, frames.back(), node, 0)) return status;
          }
        }
        reorderRuns |= !keep;
        if (reorderRuns)
          if (auto status = peach_txn_insert(txn, m.content, frames.empty() ? node : frames.front(), 0)) return status;
        // a text node takes its style from the parent it is placed in
        if (html && !keep)
          if (auto status = element(d, txn, node, run.image ? PEACH_MARKDOWN_ELEMENT_IMG : PEACH_MARKDOWN_ELEMENT_TEXT,
                  0, run.image ? std::string_view(run.text) : std::string_view())) return status;
        const bool runStyleChanged = !keep || run.format != old->block.runs[r].format ||
            run.token != old->block.runs[r].token ||
            run.widthUnit != old->block.runs[r].widthUnit || run.width != old->block.runs[r].width;
        const bool targetChanged = !keep || run.target != old->block.runs[r].target;
        const bool textChanged = !keep || run.text != old->block.runs[r].text;
        presentationChanged |= runStyleChanged || targetChanged || (run.image && textChanged);
        writes += runStyleChanged || (run.image ? targetChanged : textChanged);
        if (html) {
          if (keep && runStyleChanged && run.image && !frames.empty())
            if (auto status = element(d, txn, frames.front(), PEACH_MARKDOWN_ELEMENT_IMAGE_FRAME, run.align, run.target, &run))
              return status;
        } else if (runStyleChanged) {
          auto style = runStyle(run, d.options, b, wraps, keep);
          if (wraps && !run.image) {
            if (!(run.format & Code)) number(style, PEACH_FIELD_fontSize, d.options.font_size);
            number(style, PEACH_FIELD_lineHeight, d.options.font_size * (kBodyLineHeight / 17.0));
            if (!(run.format & Link)) color(style, PEACH_FIELD_color, d.options.foreground);
          }
          if (auto status = setStyle(txn, node, style)) return status;
        }
        if (run.image) {
          if (targetChanged) {
            peach_resource resource = 0;
            if (!run.target.empty()) {
              if (auto status = peach_resource_create(d.core, run.target.data(), run.target.size(), &resource)) return status;
              resources.push_back(resource);
            }
            if (auto status = peach_txn_set_image(txn, node, resource)) return status;
          }
        } else {
#if defined(__APPLE__) && TARGET_OS_IOS
          if (!html && !keep && !run.target.empty())
            if (auto status = setTextLink(txn, node, run.target)) return status;
#endif
          if (textChanged)
            if (auto status = peach_txn_set_text(txn, node, run.text.data(), run.text.size())) return status;
        }
        if (r < m.runs.size()) m.runs[r] = node;
        else m.runs.push_back(node);
        if (html) {
          if (r < m.frames.size()) m.frames[r] = std::move(frames);
          else m.frames.push_back(std::move(frames));
        }
      }
      if (reuse) {
        for (size_t r = 0; r < old->runs.size(); ++r) {
          if (r >= b.runs.size() || old->runs[r] != m.runs[r]) {
            if (auto status = peach_txn_release(txn, old->runs[r])) return status;
            if (html) if (auto status = releaseFrames(txn, old->frames[r])) return status;
            ++writes;
          }
        }
      }
      m.runs.resize(b.runs.size());
      if (html) m.frames.resize(b.runs.size());
    }
    if (presentationChanged) m.presentation = ++d.nextPresentation;
    m.block = std::move(b);
  }
  for (size_t i = 0; i < previous.size(); ++i) {
    if (previous[i].node && (i >= next.size() || previous[i].node != next[i].node)) {
      if (auto status = release(txn, previous[i])) return status;
      ++writes;
    }
  }
  return PEACH_OK;
}

uint32_t rowCount(const std::vector<Mounted>& blocks) {
  return std::count_if(blocks.begin(), blocks.end(), [](const Mounted& m) { return m.block.depth == 0; });
}

peach_status mountRows(peach_markdown& d, peach_txn* txn, std::vector<Block> blocks,
    const std::vector<Mounted>& previous, std::vector<Mounted>& next,
    std::vector<peach_resource>& resources, uint64_t& writes, uint32_t& row, BlockType& preceding) {
  const size_t base = next.size();
  next.resize(base + blocks.size());
  size_t oldStart = 0;
  bool reorder = false;
  for (size_t start = 0; start < blocks.size(); ++row) {
    size_t end = start + 1;
    while (end < blocks.size() && blocks[end].depth) ++end;
    const auto source = std::span(blocks).subspan(start, end - start);
    for (auto& block : source)
      if (block.parent >= 0) block.parent -= start;
    size_t oldEnd = oldStart;
    if (oldStart < previous.size()) {
      oldEnd = oldStart + 1;
      while (oldEnd < previous.size() && previous[oldEnd].block.depth) ++oldEnd;
    }
    const auto old = std::span(previous).subspan(oldStart, oldEnd - oldStart);
    auto mounted = std::span(next).subspan(base + start, end - start);
    const bool active = !d.virtualized || (row >= d.first && row < d.end);
    RowPlacement placement{d.root, 0, preceding};
    if (!d.virtualized && !d.options.element)
      if (auto status = placeRow(d, txn, row, placement)) return status;
    if (auto status = mount(d, txn, placement, source, old, mounted, resources, writes, active, reorder)) return status;
    auto& root = mounted.front();
    if (root.preceding != preceding) {
      root.preceding = preceding;
      root.presentation = ++d.nextPresentation;
    }
    preceding = {root.block.kind, root.block.kind == PEACH_MARKDOWN_HEADING ? root.block.detail : 0};
    reorder |= !d.virtualized && (old.empty() || old.front().node != root.node);
    start = end;
    oldStart = oldEnd;
  }
  for (size_t at = oldStart; at < previous.size(); ++at) {
    if (!previous[at].node) continue;
    if (auto status = release(txn, previous[at])) return status;
    ++writes;
  }
  return PEACH_OK;
}

peach_status configureRows(peach_markdown& d, peach_txn* txn, const std::vector<Mounted>& sealed,
    const std::vector<Mounted>& added, const std::vector<Mounted>& tail) {
  std::vector<uint64_t> keys;
  for (const auto* blocks : {&sealed, &added, &tail})
    for (const auto& m : *blocks) if (!m.block.depth) keys.push_back(m.key);
  const peach_list_props props{uint32_t(keys.size()), d.estimate, d.lead, keys.data(), d.followEnd};
  return peach_txn_list_set(txn, d.root, &props);
}

peach_status windowRows(peach_markdown& d, uint32_t first, uint32_t end) {
  if (first == d.first && end == d.end && !d.listDirty) return PEACH_OK;
  peach_txn* txn;
  if (auto status = peach_txn_begin(d.core, d.surface, &txn)) return status;
  struct Change {
    std::vector<Mounted>* previous;
    size_t start;
    std::vector<Mounted> blocks;
  };
  std::vector<Change> changes;
  std::vector<peach_resource> resources;
  uint64_t writes = 0;
  uint32_t row = 0;
  auto status = d.listDirty ? configureRows(d, txn, d.sealed, {}, d.tail) : PEACH_OK;
  peach_node before = 0;
  if (first < d.first && d.first < end) {
    for (const auto* previous : {&d.sealed, &d.tail}) {
      for (const auto& block : *previous)
        if (!block.block.depth && block.row) { before = block.row; break; }
      if (before) break;
    }
  }
  for (auto* previous : {&d.sealed, &d.tail}) {
    for (size_t start = 0; start < previous->size() && !status; ++row) {
      size_t stop = start + 1;
      while (stop < previous->size() && (*previous)[stop].block.depth) ++stop;
      const bool active = row >= first && row < end;
      const auto old = std::span<const Mounted>(*previous).subspan(start, stop - start);
      if (active ? !old.front().row : old.front().node != 0) {
        auto& change = changes.emplace_back(previous, start, std::vector<Mounted>(old.size()));
        std::vector<Block> blocks;
        blocks.reserve(old.size());
        for (const auto& m : old) blocks.push_back(m.block);
        status = mount(d, txn, {d.root, row < d.first ? before : 0, old.front().preceding}, blocks, old,
            change.blocks, resources, writes, active);
        if (!status && active) status = peach_txn_list_bind(txn, change.blocks.front().row, row);
      }
      start = stop;
    }
  }
  if (!status) status = releaseGroups(txn, d.groups, {});
  if (!status) status = peach_txn_commit(txn);
  if (status) peach_txn_abandon(txn);
  for (auto resource : resources) peach_resource_release(d.core, resource);
  if (status) return status;
  for (auto& change : changes)
    std::move(change.blocks.begin(), change.blocks.end(), change.previous->begin() + change.start);
  retainGroups(d.groups, {});
  d.first = first;
  d.end = end;
  d.stats.node_writes += writes;
  d.configuredCount = row;
  d.listDirty = false;
  return PEACH_OK;
}

peach_status bindRows(peach_markdown& d, peach_txn* txn, const std::vector<Mounted>& sealed,
    const std::vector<Mounted>& added, const std::vector<Mounted>& tail) {
  if (!d.virtualized) return PEACH_OK;
  if (auto status = configureRows(d, txn, sealed, added, tail)) return status;
  uint32_t index = d.sealedRows;
  for (const auto* blocks : {&added, &tail}) {
    for (const auto& m : *blocks) if (!m.block.depth) {
      if (m.row) if (auto status = peach_txn_list_bind(txn, m.row, index)) return status;
      ++index;
    }
  }
  return PEACH_OK;
}

void acceptRows(peach_markdown& d, uint32_t row, BlockType lastSealed,
    std::vector<Mounted> newSealed, std::vector<Mounted> nextTail, const GroupSizes& keptGroups) {
  d.sealedRows = row - rowCount(nextTail);
  d.lastSealed = lastSealed;
  if (d.sealed.empty()) d.sealed = std::move(newSealed);
  else std::move(newSealed.begin(), newSealed.end(), std::back_inserter(d.sealed));
  d.tail = std::move(nextTail);
  retainGroups(d.groups, keptGroups);
}

peach_status update(peach_markdown& d, std::string_view input, bool finish,
    bool replaceOpen = false, bool streaming = true, peach_node parent = 0) {
  if (d.stats.finished) return PEACH_E_STATE;
  const std::string bytes = d.pending + std::string(input);
  const size_t complete = utf8Prefix(bytes);
  if (complete == SIZE_MAX || (finish && complete != bytes.size())) return PEACH_E_INVALID;
  peach_txn* txn;
  if (auto status = peach_txn_begin(d.core, d.surface, &txn)) return status;
  if (parent && d.options.element) {
    // html: the document's elements are the host element's own children
    d.root = parent;
  } else if (parent) {
    auto status = peach_txn_create(txn, PEACH_NODE_BOX, &d.root);
    if (!status) status = peach_txn_insert(txn, parent, d.root, 0);
    if (status) { peach_txn_abandon(txn); return status; }
  }
  if (!d.stats.appends && !d.options.element) {
    Styles root;
    number(root, PEACH_FIELD_userSelect, PEACH_ENUM_userSelect_text);
    color(root, PEACH_FIELD_backgroundColor, d.options.background);
    color(root, PEACH_FIELD_color, d.options.foreground);
    if (auto status = setStyle(txn, d.root, root)) { peach_txn_abandon(txn); return status; }
  }
  const size_t original = d.source.size();
  std::string previousSource;
  if (replaceOpen) previousSource.swap(d.source);
  bool cr = !replaceOpen && d.cr;
  for (size_t i = 0; i < complete; ++i) {
    const char c = bytes[i];
    if (c == '\n' && cr) { cr = false; continue; }
    cr = c == '\r';
    d.source += cr ? '\n' : c;
  }
  auto framer = replaceOpen ? Framer{} : d.framer;
  auto cuts = framer.scan(d.source);
  if (finish && (cuts.empty() || cuts.back() != d.source.size())) cuts.push_back(d.source.size());
  const size_t sealed = cuts.empty() ? 0 : cuts.back();
  if (sealed < d.source.size() || cuts.empty()) cuts.push_back(d.source.size());
  std::vector<Mounted> newSealed, nextTail;
  std::vector<peach_resource> resources;
  uint64_t writes = 0, parsed = 0;
  size_t at = 0;
  uint32_t row = d.sealedRows;
  auto preceding = d.lastSealed;
  auto lastSealed = preceding;
  GroupSizes oldGroups;
  for (size_t level = 0; level < d.groups.size(); ++level) oldGroups[level] = d.groups[level].size();
  peach_status status = PEACH_OK;
  for (size_t end : cuts) {
    std::vector<Block> blocks;
    const auto source = std::string_view(d.source).substr(at, end - at);
    parsed += source.size();
    if (!parse(source, blocks, !finish && streaming && end > sealed)) { status = PEACH_E_INVALID; break; }
    const std::vector<Mounted> empty;
    status = mountRows(d, txn, std::move(blocks), at == 0 ? d.tail : empty,
        end <= sealed ? newSealed : nextTail, resources, writes, row, preceding);
    if (status) break;
    if (end <= sealed) lastSealed = preceding;
    at = end;
  }
  const auto keptGroups = groupsNeeded(d.virtualized || d.options.element ? 0 : row);
  if (!status) status = releaseGroups(txn, d.groups, keptGroups);
  bool rowsChanged = false;
  if (!status && d.virtualized) {
    rowsChanged = d.listDirty || row != d.configuredCount;
    auto old = d.tail.begin();
    for (const auto* blocks : {&newSealed, &nextTail}) {
      for (const auto& m : *blocks) {
        if (rowsChanged || m.block.depth) continue;
        old = std::find_if(old, d.tail.end(), [](const Mounted& previous) {
          return previous.block.depth == 0;
        });
        rowsChanged = old == d.tail.end() || m.key != old->key || m.row != old->row;
        if (!rowsChanged) ++old;
      }
    }
    if (rowsChanged) status = bindRows(d, txn, d.sealed, newSealed, nextTail);
  }
  const bool commit = writes || rowsChanged || oldGroups != keptGroups || !d.stats.appends;
  if (!status && commit) status = peach_txn_commit(txn);
  if (status || !commit) peach_txn_abandon(txn);
  for (auto resource : resources) peach_resource_release(d.core, resource);
  if (status) {
    retainGroups(d.groups, oldGroups);
    if (replaceOpen) d.source = std::move(previousSource);
    else d.source.resize(original);
    return status;
  }
  d.sealedSourceLength += utf16Length(std::string_view(d.source).substr(0, sealed));
  acceptRows(d, row, lastSealed, std::move(newSealed), std::move(nextTail), keptGroups);
  d.source.erase(0, sealed);
  framer.scanned -= sealed;
  framer.start -= sealed;
  if (framer.blank) framer.blank -= sealed;
  d.framer = framer;
  d.pending = bytes.substr(complete);
  d.cr = cr;
  d.stats.source_bytes += input.size();
  if (replaceOpen) d.stats.source_bytes -= original;
  d.stats.parsed_bytes += parsed;
  d.stats.appends += !finish;
  d.stats.node_writes += writes;
  d.stats.blocks = d.sealed.size() + d.tail.size();
  d.stats.sealed_blocks = d.sealed.size();
  d.stats.pending_utf8_bytes = d.pending.size();
  d.stats.finished = finish;
  d.streaming = streaming;
  d.configuredCount = row;
  d.listDirty = false;
  return PEACH_OK;
}

peach_status newDocument(peach_core* core, peach_surface surface, const peach_markdown_options& options,
    peach_markdown** out) {
  if (!validOptions(options)) return PEACH_E_INVALID;
  auto* d = new (std::nothrow) peach_markdown{core, surface, 0, options};
  if (!d) return PEACH_E_NO_MEMORY;
  if (options.code_font_family) d->codeFamily.assign(options.code_font_family, options.code_font_family_len);
  d->options.code_font_family = d->codeFamily.data();
  *out = d;
  return PEACH_OK;
}
peach_status applyParsed(peach_markdown& d, const ParsedSnapshot& parsed, bool replaceOpen, peach_node parent = 0) {
  if (d.stats.finished) return PEACH_E_STATE;
  peach_txn* txn;
  if (auto status = peach_txn_begin(d.core, d.surface, &txn)) return status;
  std::vector<Mounted> newSealed, nextTail;
  if (parent) {
    // a fresh document needs at least one node per block, before inline runs.
    size_t sealed = 0, tail = 0;
    for (const auto& chunk : parsed.chunks) (chunk.sealed ? sealed : tail) += chunk.blocks.size();
    newSealed.reserve(sealed);
    const size_t nodes = sealed + tail + (d.options.element ? 0 : 1);
    if (auto status = peach_txn_reserve(txn, nodes)) { peach_txn_abandon(txn); return status; }
  }
  if (parent && d.options.element) {
    // html: the document's elements are the host element's own children
    d.root = parent;
  } else if (parent) {
    auto status = peach_txn_create(txn, PEACH_NODE_BOX, &d.root);
    if (!status) status = peach_txn_insert(txn, parent, d.root, 0);
    if (status) { peach_txn_abandon(txn); return status; }
  }
  if (!d.stats.appends && !d.options.element) {
    Styles root;
    number(root, PEACH_FIELD_userSelect, PEACH_ENUM_userSelect_text);
    color(root, PEACH_FIELD_backgroundColor, d.options.background);
    color(root, PEACH_FIELD_color, d.options.foreground);
    if (auto status = setStyle(txn, d.root, root)) { peach_txn_abandon(txn); return status; }
  }
  const size_t original = d.source.size();
  std::vector<peach_resource> resources;
  uint64_t writes = 0;
  uint32_t row = d.sealedRows;
  auto preceding = d.lastSealed;
  auto lastSealed = preceding;
  GroupSizes oldGroups;
  for (size_t level = 0; level < d.groups.size(); ++level) oldGroups[level] = d.groups[level].size();
  peach_status status = PEACH_OK;
  for (size_t index = 0; index < parsed.chunks.size(); ++index) {
    const auto& chunk = parsed.chunks[index];
    const std::vector<Mounted> empty;
    status = mountRows(d, txn, chunk.blocks, index == 0 ? d.tail : empty,
        chunk.sealed ? newSealed : nextTail, resources, writes, row, preceding);
    if (status) break;
    if (chunk.sealed) lastSealed = preceding;
  }
  const auto keptGroups = groupsNeeded(d.virtualized || d.options.element ? 0 : row);
  if (!status) status = releaseGroups(txn, d.groups, keptGroups);
  bool rowsChanged = false;
  if (!status && d.virtualized) {
    rowsChanged = d.listDirty || row != d.configuredCount;
    auto old = d.tail.begin();
    for (const auto* blocks : {&newSealed, &nextTail}) {
      for (const auto& m : *blocks) {
        if (rowsChanged || m.block.depth) continue;
        old = std::find_if(old, d.tail.end(), [](const Mounted& previous) {
          return previous.block.depth == 0;
        });
        rowsChanged = old == d.tail.end() || m.key != old->key || m.row != old->row;
        if (!rowsChanged) ++old;
      }
    }
    if (rowsChanged) status = bindRows(d, txn, d.sealed, newSealed, nextTail);
  }
  const bool commit = writes || rowsChanged || oldGroups != keptGroups || !d.stats.appends;
  if (!status && commit) status = peach_txn_commit(txn);
  if (status || !commit) peach_txn_abandon(txn);
  for (auto resource : resources) peach_resource_release(d.core, resource);
  if (status) {
    retainGroups(d.groups, oldGroups);
    return status;
  }
  d.sealedSourceLength += parsed.sealedUtf16Length;
  acceptRows(d, row, lastSealed, std::move(newSealed), std::move(nextTail), keptGroups);
  d.source = parsed.tailSource;
  d.framer = parsed.framer;
  d.pending = parsed.pending;
  d.cr = parsed.cr;
  d.stats.source_bytes += parsed.inputBytes;
  if (replaceOpen) d.stats.source_bytes -= original;
  d.stats.parsed_bytes += parsed.parsedBytes;
  d.stats.appends += 1;
  d.stats.node_writes += writes;
  d.stats.blocks = d.sealed.size() + d.tail.size();
  d.stats.sealed_blocks = d.sealed.size();
  d.stats.pending_utf8_bytes = d.pending.size();
  d.stats.finished = false;
  d.streaming = parsed.streaming;
  d.configuredCount = row;
  d.listDirty = false;
  return PEACH_OK;
}

#ifdef __wasm__
struct PrefetchedSnapshot {
  std::string source;
  ParsedSnapshot parsed;
};

std::vector<PrefetchedSnapshot> prefetched;
constexpr size_t kPrefetchEntries = 32;
constexpr size_t kPrefetchBytes = 16u << 10;

const ParsedSnapshot* findPrefetched(std::string_view source, bool streaming) {
  if (source.empty() || source.size() > kPrefetchBytes) return nullptr;
  for (const auto& entry : prefetched) {
    if (entry.parsed.streaming == streaming && entry.source == source) return &entry.parsed;
  }
  return nullptr;
}
#endif
}

bool peach::markdown::parseSnapshot(std::string_view input, bool streaming, ParsedSnapshot& out) {
  out = {};
  const size_t complete = utf8Prefix(input);
  if (complete == SIZE_MAX) return false;
  std::string normalized;
  normalized.reserve(complete);
  bool cr = false;
  for (size_t i = 0; i < complete; ++i) {
    const char c = input[i];
    if (c == '\n' && cr) { cr = false; continue; }
    cr = c == '\r';
    normalized += cr ? '\n' : c;
  }
  Framer framer;
  auto cuts = framer.scan(normalized);
  const size_t sealed = cuts.empty() ? 0 : cuts.back();
  if (sealed < normalized.size() || cuts.empty()) cuts.push_back(normalized.size());
  size_t at = 0;
  uint64_t parsed = 0;
  out.chunks.reserve(cuts.size());
  for (size_t end : cuts) {
    ParsedChunk chunk;
    const auto slice = std::string_view(normalized).substr(at, end - at);
    parsed += slice.size();
    chunk.sealed = end <= sealed;
    if (!parse(slice, chunk.blocks, streaming && end > sealed)) return false;
    out.chunks.push_back(std::move(chunk));
    at = end;
  }
  out.sealedUtf16Length = utf16Length(std::string_view(normalized).substr(0, sealed));
  out.tailSource = normalized.substr(sealed);
  framer.scanned -= sealed;
  framer.start -= sealed;
  if (framer.blank) framer.blank -= sealed;
  out.framer = framer;
  out.pending.assign(input.substr(complete));
  out.parsedBytes = parsed;
  out.inputBytes = input.size();
  out.cr = cr;
  out.streaming = streaming;
  return true;
}

peach_status peach::markdown::mountParsed(peach_core* core, peach_surface surface, peach_node parent,
    const peach_markdown_options& options, const ParsedSnapshot& parsed, peach_markdown** out) {
  if (!parent) return PEACH_E_INVALID;
  peach_markdown* d;
  if (auto status = newDocument(core, surface, options, &d)) return status;
  if (auto status = applyParsed(*d, parsed, false, parent)) { delete d; return status; }
  *out = d;
  return PEACH_OK;
}

peach_status peach::markdown::patchParsed(peach_markdown& d, const ParsedSnapshot& parsed, bool replaceOpen) {
  if (parsed.inputBytes == 0 && !replaceOpen && d.streaming == parsed.streaming) return PEACH_OK;
  return applyParsed(d, parsed, replaceOpen);
}

#ifdef __wasm__
extern "C" peach_status peach_markdown_prefetch(const char* utf8, size_t len, uint32_t streaming) {
  if (!len || len > kPrefetchBytes) return PEACH_OK;
  if (!utf8) return PEACH_E_INVALID;
  const std::string_view source(utf8, len);
  if (findPrefetched(source, streaming != 0)) return PEACH_OK;
  ParsedSnapshot parsed;
  if (!parseSnapshot(source, streaming != 0, parsed)) return PEACH_E_INVALID;
  if (prefetched.size() == kPrefetchEntries) prefetched.erase(prefetched.begin());
  prefetched.push_back({std::string(source), std::move(parsed)});
  return PEACH_OK;
}
#endif

extern "C" void peach_markdown_default_options(peach_markdown_options* out) {
  if (out) *out = {17, 13.5, 14, 20, 200, {0.11f, 0.11f, 0.12f, 1}, {0, 0, 0, 0},
      {0.0f, 0.37f, 0.77f, 1}, {0.463f, 0.463f, 0.502f, 0.12f}, "ui-monospace", 12};
}
extern "C" peach_status peach_markdown_create(peach_core* core, peach_surface surface,
    const peach_markdown_options* options, peach_markdown** out) {
  if (!core || !out) return PEACH_E_INVALID;
  peach_markdown_options resolved;
  peach_markdown_default_options(&resolved);
  if (options) resolved = *options;
  peach_markdown* d;
  if (auto status = newDocument(core, surface, resolved, &d)) return status;
  if (auto status = peach_node_create(core, surface, PEACH_NODE_BOX, &d->root)) { delete d; return status; }
  *out = d;
  return PEACH_OK;
}
extern "C" peach_node peach_markdown_root(const peach_markdown* d) { return d ? d->root : 0; }
extern "C" peach_status peach_markdown_append(peach_markdown* d, const char* utf8, size_t len) {
  if (!d || (!utf8 && len)) return PEACH_E_INVALID;
  if (!len) return d->stats.finished ? PEACH_E_STATE : PEACH_OK;
  return update(*d, {utf8, len}, false);
}
extern "C" peach_status peach_markdown_finish(peach_markdown* d) {
  return d ? update(*d, {}, true) : PEACH_E_INVALID;
}
peach_status peach::markdown::mount(peach_core* core, peach_surface surface, peach_node parent,
    const peach_markdown_options& options, std::string_view input, bool streaming, peach_markdown** out) {
  if (!parent) return PEACH_E_INVALID;
  peach_markdown* d;
  if (auto status = newDocument(core, surface, options, &d)) return status;
  d->spaceBetweenBlocks = true;
  const ParsedSnapshot* parsed = nullptr;
#ifdef __wasm__
  parsed = findPrefetched(input, streaming);
#endif
  const auto status = parsed ? applyParsed(*d, *parsed, false, parent)
                             : update(*d, input, false, false, streaming, parent);
  if (status) { delete d; return status; }
  *out = d;
  return PEACH_OK;
}
peach_status peach::markdown::patch(peach_markdown& d, std::string_view input,
    bool replaceOpen, bool streaming) {
  if (input.empty() && !replaceOpen && d.streaming == streaming) return PEACH_OK;
#ifdef __wasm__
  if (!d.stats.appends) {
    if (const auto* parsed = findPrefetched(input, streaming))
      return patchParsed(d, *parsed, replaceOpen);
  }
#endif
  return update(d, input, false, replaceOpen, streaming);
}
size_t peach::markdown::sealedSourceLength(const peach_markdown& d) { return d.sealedSourceLength; }
extern "C" peach_status peach_markdown_mount_snapshot(peach_core* core, peach_surface surface,
    peach_node parent, const peach_markdown_options* options, const char* utf8,
    size_t len, uint32_t streaming, peach_markdown** out) {
  if (!core || !options || !out || (!utf8 && len)) return PEACH_E_INVALID;
  return mount(core, surface, parent, *options, {utf8, len}, streaming != 0, out);
}
extern "C" peach_status peach_markdown_patch_snapshot(peach_markdown* d, const char* utf8,
    size_t len, uint32_t replaceOpen, uint32_t streaming) {
  if (!d || (!utf8 && len)) return PEACH_E_INVALID;
  return patch(*d, {utf8, len}, replaceOpen != 0, streaming != 0);
}
extern "C" size_t peach_markdown_sealed_source_length(const peach_markdown* d) {
  return d ? sealedSourceLength(*d) : 0;
}
extern "C" peach_status peach_markdown_virtualize(peach_markdown* d, double estimate,
    double lead, uint32_t followEnd) {
  if (!d || !std::isfinite(estimate) || estimate <= 0 || !std::isfinite(lead) ||
      lead < 0 || lead > 8 || followEnd > 1) return PEACH_E_INVALID;
  const bool wasVirtualized = d->virtualized;
  const double oldEstimate = d->estimate, oldLead = d->lead;
  const uint32_t oldFollow = d->followEnd;
  d->virtualized = true;
  d->estimate = estimate;
  d->lead = lead;
  d->followEnd = followEnd;
  d->listDirty = true;
  const auto status = windowRows(*d, d->first, d->end);
  if (status) {
    d->virtualized = wasVirtualized;
    d->estimate = oldEstimate;
    d->lead = oldLead;
    d->followEnd = oldFollow;
  }
  return status;
}
extern "C" uint32_t peach_markdown_row_count(const peach_markdown* d) {
  return d ? d->sealedRows + rowCount(d->tail) : 0;
}
extern "C" peach_status peach_markdown_row_key(const peach_markdown* d, uint32_t index, uint64_t* out) {
  if (!d || !out) return PEACH_E_INVALID;
  for (const auto* blocks : {&d->sealed, &d->tail})
    for (const auto& m : *blocks) if (!m.block.depth) {
      if (!index--) { *out = m.key; return PEACH_OK; }
    }
  return PEACH_E_INVALID;
}
extern "C" peach_status peach_markdown_window(peach_markdown* d, uint32_t first, uint32_t end) {
  if (!d || !d->virtualized || first > end || end > peach_markdown_row_count(d)) return PEACH_E_INVALID;
  if (first == d->first && end == d->end) return PEACH_OK;
  return windowRows(*d, first, end);
}
extern "C" peach_status peach_markdown_destroy(peach_markdown* d) {
  if (!d) return PEACH_E_INVALID;
  peach_txn* txn;
  if (auto status = peach_txn_begin(d->core, d->surface, &txn)) return status;
  peach_status status = PEACH_OK;
  for (const auto* blocks : {&d->sealed, &d->tail})
    for (const auto& m : *blocks) if (!status) status = release(txn, m);
  if (!status) status = releaseGroups(txn, d->groups, {});
  if (!status && !d->options.element) status = peach_txn_release(txn, d->root);
  if (!status) status = peach_txn_commit(txn);
  if (status) peach_txn_abandon(txn);
  if (!status) delete d;
  return status;
}
extern "C" peach_status peach_markdown_get_stats(const peach_markdown* d, peach_markdown_stats* out) {
  if (!d || !out) return PEACH_E_INVALID;
  *out = d->stats;
  return PEACH_OK;
}
extern "C" peach_status peach_markdown_read(const peach_markdown* d, uint32_t index, peach_markdown_block* out) {
  if (!d || !out || index >= d->stats.blocks) return PEACH_E_INVALID;
  const auto& m = index < d->sealed.size() ? d->sealed[index] : d->tail[index - d->sealed.size()];
  *out = {m.node, m.block.kind, m.block.depth, m.block.detail, m.block.language.data(), m.block.language.size()};
  return PEACH_OK;
}
PresentationBlock peach::markdown::presentation(const peach_markdown& d, uint32_t index) {
  const auto& m = index < d.sealed.size() ? d.sealed[index] : d.tail[index - d.sealed.size()];
  const auto content = tableCell(m.block) || m.block.kind == PEACH_MARKDOWN_CODE ? m.content : 0;
  return {m.node, m.block.detail >= 0xfffffffeu ? m.marker : 0, content, m.key, m.presentation,
      m.block.kind, m.block.detail, m.block.depth, m.container, m.preceding, m.marker, m.track};
}
extern "C" peach_status peach_markdown_presentation_read(const peach_markdown* d,
    uint32_t index, peach_markdown_presentation* out) {
  if (!d || !out || index >= d->stats.blocks) return PEACH_E_INVALID;
  const auto block = presentation(*d, index);
  *out = {block.node, block.taskMarker, block.content, block.key, block.revision,
      block.kind, block.detail, block.depth, block.container, {block.preceding.kind, block.preceding.detail},
      block.marker};
  return PEACH_OK;
}
extern "C" peach_status peach_markdown_target(const peach_markdown* d, peach_node node, const char** utf8, size_t* len) {
  if (!d || !utf8 || !len) return PEACH_E_INVALID;
  for (const auto* blocks : {&d->sealed, &d->tail})
    for (const auto& m : *blocks)
      for (size_t r = 0; r < m.runs.size(); ++r)
        if (m.runs[r] == node && !m.block.runs[r].target.empty()) {
          *utf8 = m.block.runs[r].target.data(); *len = m.block.runs[r].target.size(); return PEACH_OK;
        }
  *utf8 = nullptr; *len = 0;
  return PEACH_OK;
}

extern "C" uint32_t peach_markdown_run_count(const peach_markdown* d, uint32_t block) {
  if (!d || block >= d->stats.blocks) return 0;
  const auto& m = block < d->sealed.size() ? d->sealed[block] : d->tail[block - d->sealed.size()];
  return static_cast<uint32_t>(m.runs.size());
}

extern "C" peach_status peach_markdown_run_read(const peach_markdown* d, uint32_t block,
    uint32_t index, peach_markdown_run* out) {
  if (!d || !out || block >= d->stats.blocks) return PEACH_E_INVALID;
  const auto& m = block < d->sealed.size() ? d->sealed[block] : d->tail[block - d->sealed.size()];
  if (index >= m.runs.size()) return PEACH_E_INVALID;
  const auto& run = m.block.runs[index];
  const std::string_view alt = run.image ? std::string_view(run.text) : std::string_view();
  *out = {m.runs[index], run.format, run.token, run.image, run.target.data(), run.target.size(), alt.data(), alt.size(),
      run.align, run.widthUnit, run.width};
  return PEACH_OK;
}

extern "C" peach_status peach_markdown_task_read(peach_markdown* d, uint32_t block,
    peach_markdown_task* out) {
  if (!d || !out || block >= d->stats.blocks) return PEACH_E_INVALID;
  const auto mounted = [&](uint32_t at) -> Mounted& {
    return at < d->sealed.size() ? d->sealed[at] : d->tail[at - d->sealed.size()];
  };
  const auto& item = mounted(block);
  if (item.block.kind != PEACH_MARKDOWN_ITEM || item.block.detail < 0xfffffffeu) return PEACH_E_INVALID;
  if (!item.node) return PEACH_E_STATE;
  uint32_t index = 0;
  for (uint32_t at = 0; at < block; ++at) {
    const auto& b = mounted(at).block;
    index += b.kind == PEACH_MARKDOWN_ITEM && b.detail >= 0xfffffffeu;
  }
  d->taskText.clear();
  for (uint32_t at = block + 1; at < d->stats.blocks; ++at) {
    const auto& b = mounted(at).block;
    if (b.depth <= item.block.depth || b.kind == PEACH_MARKDOWN_LIST) break;
    if (!textual(b)) continue;
    for (const auto& run : b.runs) d->taskText += run.text;
    break;
  }
  const auto newline = d->taskText.find('\n');
  if (newline != std::string::npos) d->taskText.resize(newline);
  const auto first = d->taskText.find_first_not_of(" \t\r\n");
  d->taskText = first == std::string::npos ? "" : d->taskText.substr(first, d->taskText.find_last_not_of(" \t\r\n") - first + 1);
  *out = {item.marker, index, uint32_t(item.checked), d->taskText.data(), d->taskText.size()};
  return PEACH_OK;
}

extern "C" peach_status peach_markdown_task_toggle(peach_markdown* d, uint32_t block,
    peach_markdown_task* out) {
  if (auto status = peach_markdown_task_read(d, block, out)) return status;
  auto& item = block < d->sealed.size() ? d->sealed[block] : d->tail[block - d->sealed.size()];
  const char* marker = item.checked ? "\xe2\x98\x90" : "\xe2\x98\x91";
  peach_txn* txn;
  if (auto status = peach_txn_begin(d->core, d->surface, &txn)) return status;
  auto status = d->options.element ? element(*d, txn, item.marker, PEACH_MARKDOWN_ELEMENT_TASK, !item.checked)
                                   : peach_txn_set_text(txn, item.marker, marker, 3);
  if (!status) status = peach_txn_commit(txn);
  if (status) { peach_txn_abandon(txn); return status; }
  item.checked = !item.checked;
  out->checked = item.checked;
  ++d->stats.node_writes;
  return PEACH_OK;
}

size_t peach::markdown::openTextLength(const peach_markdown& d) {
  size_t length = 0;
  for (const auto& m : d.tail) if (textual(m.block)) length += utf16Length(visibleText(m));
  return length;
}

extern "C" size_t peach_markdown_text_length(const peach_markdown* d) {
  if (!d) return 0;
  size_t length = openTextLength(*d);
  for (const auto& m : d->sealed) if (textual(m.block)) length += utf16Length(visibleText(m));
  return length;
}

size_t peach::markdown::visibleRanges(const peach_markdown& d, uint32_t first, size_t previous,
    peach_markdown_tail_range* out, size_t cap) {
  size_t count = 0;
  size_t position = 0;
  for (uint32_t at = first; at < d.stats.blocks; ++at) {
    const auto& m = at < d.sealed.size() ? d.sealed[at] : d.tail[at - d.sealed.size()];
    if (!textual(m.block)) continue;
    if (floated(m.block)) {
      for (size_t r = 0; r < m.block.runs.size(); ++r) {
        const auto& run = m.block.runs[r];
        if (run.image) {
          ++position;
          continue;
        }
        const auto start = previous <= position ? 0 : byteAtUtf16(run.text, previous - position);
        if (count < cap) out[count] = {m.runs.empty() ? 0 : m.runs[r], start, run.text.size()};
        ++count;
        position += utf16Length(run.text);
      }
      continue;
    }
    const auto text = visibleText(m);
    const auto length = utf16Length(text);
    const auto start = previous <= position ? 0 : byteAtUtf16(text, previous - position);
    if (count < cap) out[count] = {tableCell(m.block) ? m.content : m.node, start, text.size()};
    ++count;
    position += length;
  }
  return count;
}

std::vector<peach_markdown_tail_range> peach::markdown::appendedText(const peach_markdown& document,
    uint32_t first, size_t previousLength) {
  std::vector<peach_markdown_tail_range> ranges(document.stats.blocks > first ? document.stats.blocks - first : 0);
  const size_t count = visibleRanges(document, first, previousLength, ranges.data(), ranges.size());
  if (count > ranges.size()) {
    ranges.resize(count);
    visibleRanges(document, first, previousLength, ranges.data(), count);
  } else {
    ranges.resize(count);
  }
  std::erase_if(ranges, [](const auto& range) { return !range.node || range.start >= range.end; });
  return ranges;
}

extern "C" peach_status peach_markdown_tail_ranges(const peach_markdown* d, size_t previous,
    peach_markdown_tail_range* out, size_t cap, size_t* count) {
  if (!d || !count || (cap && !out)) return PEACH_E_INVALID;
  *count = visibleRanges(*d, 0, previous, out, cap);
  return PEACH_OK;
}

void peach::markdown::forget(peach_markdown* d) { delete d; }
#pragma clang attribute pop
