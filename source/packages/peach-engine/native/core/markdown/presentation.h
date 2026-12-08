#pragma once

#include "parser.h"
#include "../peach_core_markdown.h"
#include <string_view>

namespace peach::markdown {
peach_status setTextLink(peach_txn* txn, peach_node node, std::string_view url);

struct BlockType {
  uint32_t kind = UINT32_MAX, detail = 0;
  bool operator==(const BlockType&) const = default;
};
struct PresentationBlock {
  peach_node node, taskMarker;
  peach_node content;
  uint64_t key, revision;
  uint32_t kind, detail, depth, container;
  BlockType preceding;
  peach_node marker, track;
};
struct ParsedChunk {
  std::vector<Block> blocks;
  bool sealed = false;
};
struct ParsedSnapshot {
  std::string tailSource;
  std::string pending;
  Framer framer;
  size_t sealedUtf16Length = 0;
  uint64_t parsedBytes = 0;
  size_t inputBytes = 0;
  bool cr = false;
  bool streaming = false;
  std::vector<ParsedChunk> chunks;
};
bool parseSnapshot(std::string_view input, bool streaming, ParsedSnapshot& out);
peach_status mountParsed(peach_core* core, peach_surface surface, peach_node parent,
    const peach_markdown_options& options, const ParsedSnapshot& parsed, peach_markdown** out);
peach_status patchParsed(peach_markdown& document, const ParsedSnapshot& parsed, bool replaceOpen);

// snapshots use lf-normalized utf-8 and a utf-16 boundary for the sealed prefix.
peach_status mount(peach_core* core, peach_surface surface, peach_node parent,
    const peach_markdown_options& options, std::string_view input, bool streaming, peach_markdown** out);
peach_status patch(peach_markdown& document, std::string_view input, bool replaceOpen, bool streaming);
size_t sealedSourceLength(const peach_markdown& document);
PresentationBlock presentation(const peach_markdown& document, uint32_t index);
size_t openTextLength(const peach_markdown& document);
size_t visibleRanges(const peach_markdown& document, uint32_t first, size_t previousLength,
    peach_markdown_tail_range* out, size_t capacity);
std::vector<peach_markdown_tail_range> appendedText(const peach_markdown& document, uint32_t first, size_t previousLength);
// frees a document struct whose scene nodes are already torn down with its surface
void forget(peach_markdown* document);
}
