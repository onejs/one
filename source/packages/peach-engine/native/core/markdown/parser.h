#pragma once

#include "../peach_core_markdown.h"
#include <string>
#include <string_view>
#include <vector>

namespace peach::markdown {
enum Format : uint32_t {
  Bold = PEACH_MARKDOWN_BOLD,
  Italic = PEACH_MARKDOWN_ITALIC,
  Strike = PEACH_MARKDOWN_STRIKE,
  Code = PEACH_MARKDOWN_INLINE_CODE,
  Link = PEACH_MARKDOWN_LINK,
};
enum Token : uint32_t {
  Plain = PEACH_MARKDOWN_PLAIN,
  Keyword = PEACH_MARKDOWN_KEYWORD,
  String = PEACH_MARKDOWN_STRING,
  Number = PEACH_MARKDOWN_NUMBER,
  Comment = PEACH_MARKDOWN_COMMENT,
  Function = PEACH_MARKDOWN_FUNCTION,
  Type = PEACH_MARKDOWN_TYPE,
  Property = PEACH_MARKDOWN_PROPERTY,
  Tag = PEACH_MARKDOWN_TAG,
  Attribute = PEACH_MARKDOWN_ATTRIBUTE,
  Operator = PEACH_MARKDOWN_OPERATOR,
  Punctuation = PEACH_MARKDOWN_PUNCTUATION,
  Inserted = PEACH_MARKDOWN_INSERTED,
  Deleted = PEACH_MARKDOWN_DELETED,
};
struct Run {
  std::string text, target;
  uint32_t format = 0, token = Plain;
  bool image = false;
  // an html image: PEACH_MARKDOWN_FLOAT_LEFT or _RIGHT, and its width in points or percent
  uint32_t align = 0, widthUnit = 0;
  double width = 0;
  bool operator==(const Run& other) const {
    return text == other.text && target == other.target && format == other.format &&
        token == other.token && image == other.image && align == other.align &&
        widthUnit == other.widthUnit && width == other.width;
  }
};
struct Block {
  uint32_t kind = PEACH_MARKDOWN_PARAGRAPH, detail = 0, depth = 0;
  int parent = -1;
  std::string language;
  std::vector<Run> runs;
  bool operator==(const Block& other) const {
    return kind == other.kind && detail == other.detail && depth == other.depth &&
        parent == other.parent && language == other.language && runs == other.runs;
  }
};
bool parse(std::string_view source, std::vector<Block>& blocks, bool streaming = false);
void highlight(Block& block);
// complete, unambiguous top-level boundaries, scanned once as lines arrive
struct Framer {
  size_t scanned = 0, start = 0, blank = 0;
  char fence = 0, list = 0;
  size_t fenceLength = 0;
  bool quote = false, indented = false, fenceSeals = false;
  bool floating = false;
  std::vector<size_t> scan(std::string_view source);
};
// complete prefix length, or SIZE_MAX for invalid utf-8
size_t utf8Prefix(std::string_view source);
}
