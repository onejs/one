// off the paint path: compiled for size in every build, as the gpu builds already are (the cpu build is -O3)
#pragma clang attribute push (__attribute__((minsize)), apply_to = function)
#include "parser.h"
#include "../../third_party/md4c/md4c.h"
extern "C" {
#include "../../third_party/md4c/entity.h"
}
#include <algorithm>
#include <cctype>
#include <limits>

namespace peach::markdown {
namespace {
bool space(char c) { return c == ' ' || c == '\t' || c == '\r'; }
bool whitespace(char c) { return space(c) || c == '\n'; }
std::string_view trim(std::string_view s) {
  while (!s.empty() && space(s.front())) s.remove_prefix(1);
  while (!s.empty() && space(s.back())) s.remove_suffix(1);
  return s;
}
void codepoint(std::string& out, unsigned value) {
  if (value == 0 || value > 0x10ffff || (value >= 0xd800 && value <= 0xdfff)) value = 0xfffd;
  if (value < 0x80) out += char(value);
  else if (value < 0x800) { out += char(0xc0 | value >> 6); out += char(0x80 | (value & 63)); }
  else if (value < 0x10000) {
    out += char(0xe0 | value >> 12); out += char(0x80 | ((value >> 6) & 63)); out += char(0x80 | (value & 63));
  } else {
    out += char(0xf0 | value >> 18); out += char(0x80 | ((value >> 12) & 63));
    out += char(0x80 | ((value >> 6) & 63)); out += char(0x80 | (value & 63));
  }
}

std::string entity(std::string_view text) {
  std::string out;
  if (text.size() > 3 && text[1] == '#') {
    unsigned value = 0, base = 10;
    size_t at = 2;
    if (text[at] == 'x' || text[at] == 'X') { base = 16; ++at; }
    const size_t digits = text.size() - at - 1;
    if (!digits || digits > (base == 16 ? 6 : 7)) return std::string(text);
    for (; at + 1 < text.size(); ++at) {
      const unsigned char c = text[at];
      const unsigned lower = c | 32;
      const unsigned digit = c >= '0' && c <= '9' ? c - '0' :
          lower >= 'a' && lower <= 'f' ? lower - 'a' + 10 : 16;
      if (digit >= base) return std::string(text);
      value = value > 0x10ffff ? 0x110000 : value * base + digit;
    }
    codepoint(out, value);
  } else if (const auto* found = entity_lookup(text.data(), text.size())) {
    codepoint(out, found->codepoints[0]);
    if (found->codepoints[1]) codepoint(out, found->codepoints[1]);
  } else out = text;
  return out;
}

std::string htmlAttribute(std::string_view value) {
  std::string out;
  while (!value.empty()) {
    const auto amp = value.find('&');
    if (amp == std::string_view::npos) {
      out += value;
      break;
    }
    out += value.substr(0, amp);
    value.remove_prefix(amp);
    const auto end = value.substr(1, 49).find_first_of("&;");
    if (end != std::string_view::npos && value[end + 1] == ';') {
      out += entity(value.substr(0, end + 2));
      value.remove_prefix(end + 2);
    } else {
      out += '&';
      value.remove_prefix(1);
    }
  }
  return out;
}

std::string attribute(const MD_ATTRIBUTE& a) {
  if (!a.size) return {};
  std::string out;
  for (size_t i = 0; a.substr_offsets[i] < a.size; ++i) {
    std::string_view part(a.text + a.substr_offsets[i], a.substr_offsets[i + 1] - a.substr_offsets[i]);
    if (a.substr_types[i] == MD_TEXT_ENTITY) out += entity(part);
    else if (a.substr_types[i] == MD_TEXT_NULLCHAR) out += "\xef\xbf\xbd";
    else out += part;
  }
  return out;
}

// github's <img src alt width align>; any other raw html stays text
bool htmlImage(std::string_view tag, Run& out) {
  std::string_view rest = tag.substr(4, tag.size() - 5);
  if (!rest.empty() && rest.back() == '/') rest.remove_suffix(1);
  if (rest.empty() || !space(rest.front())) return false;
  std::string align, widthValue;
  out = Run{};
  out.image = true;
  for (rest = trim(rest); !rest.empty(); rest = trim(rest)) {
    size_t at = 0;
    while (at < rest.size() && !space(rest[at]) && rest[at] != '=') ++at;
    std::string name(rest.substr(0, at));
    for (auto& c : name) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    rest = trim(rest.substr(at));
    std::string_view value;
    if (!rest.empty() && rest.front() == '=') {
      rest = trim(rest.substr(1));
      const char quote = rest.empty() ? 0 : rest.front();
      if (quote == '"' || quote == '\'') {
        const size_t close = rest.find(quote, 1);
        if (close == std::string_view::npos) return false;
        value = rest.substr(1, close - 1);
        rest.remove_prefix(close + 1);
      } else {
        at = 0;
        while (at < rest.size() && !space(rest[at])) ++at;
        value = rest.substr(0, at);
        rest.remove_prefix(at);
      }
    }
    if (name == "src") out.target = htmlAttribute(value);
    else if (name == "alt") out.text = htmlAttribute(value);
    else if (name == "align") align = htmlAttribute(value);
    else if (name == "width") widthValue = htmlAttribute(value);
  }
  if (out.target.empty()) return false;
  if (align == "left") out.align = PEACH_MARKDOWN_FLOAT_LEFT;
  if (align == "right") out.align = PEACH_MARKDOWN_FLOAT_RIGHT;
  std::string_view width = widthValue;
  const auto unit = width.ends_with('%') ? PEACH_STYLE_PERCENT : PEACH_STYLE_POINT;
  if (width.ends_with('%')) width.remove_suffix(1);
  else if (width.ends_with("px")) width.remove_suffix(2);
  double value = 0, fraction = 1;
  bool decimal = false;
  for (const char c : width) {
    if (c == '.' && !decimal) decimal = true;
    else if (c < '0' || c > '9') {
      value = 0;
      break;
    } else if (decimal) {
      fraction *= 0.1;
      value += (c - '0') * fraction;
    } else {
      value = value * 10 + c - '0';
      if (value > std::numeric_limits<float>::max()) {
        value = 0;
        break;
      }
    }
  }
  if (value > 0 && (unit == PEACH_STYLE_POINT || value <= 100)) {
    out.width = value;
    out.widthUnit = unit;
  }
  return true;
}

struct Parser {
  std::vector<Block>& blocks;
  std::vector<int> parents;
  std::vector<int> inlineTargets;
  std::vector<Run> spans{Run{}};
  std::vector<unsigned> ordered;
  unsigned images = 0, bodyRows = 0;
  bool body = false;
  // a paragraph of only floated images wraps the paragraph that follows it
  Block floating;

  void flushFloating() {
    if (floating.runs.empty()) return;
    blocks.push_back(std::move(floating));
    floating = Block{};
  }

  int content() {
    const int parent = parents.back();
    if (blocks[parent].kind != PEACH_MARKDOWN_ITEM) return parent;
    if (inlineTargets.back() < 0) {
      Block paragraph;
      paragraph.parent = parent;
      paragraph.depth = blocks[parent].depth + 1;
      inlineTargets.back() = blocks.size();
      blocks.push_back(std::move(paragraph));
    }
    return inlineTargets.back();
  }

  void add(std::string_view text) {
    if (parents.empty()) return;
    auto& runs = blocks[content()].runs;
    Run run = spans.back();
    run.text = text;
    if (images) {
      if (!runs.empty() && runs.back().image) runs.back().text += text;
      return;
    }
    if (!runs.empty()) {
      auto& last = runs.back();
      if (!last.image && last.format == run.format && last.token == run.token && last.target == run.target) {
        last.text += text;
        return;
      }
    }
    runs.push_back(std::move(run));
  }

  static int enterBlock(MD_BLOCKTYPE type, void* detail, void* user) {
    auto& p = *static_cast<Parser*>(user);
    if (type == MD_BLOCK_DOC) return 0;
    if (!p.inlineTargets.empty()) p.inlineTargets.back() = -1;
    Block block;
    block.parent = p.parents.empty() ? -1 : p.parents.back();
    block.depth = p.parents.size();
    if (type == MD_BLOCK_P && p.floating.parent == block.parent) std::swap(block.runs, p.floating.runs);
    p.flushFloating();
    switch (type) {
      case MD_BLOCK_QUOTE: block.kind = PEACH_MARKDOWN_QUOTE; break;
      case MD_BLOCK_UL: case MD_BLOCK_OL:
        block.kind = PEACH_MARKDOWN_LIST;
        block.detail = type == MD_BLOCK_OL ? static_cast<MD_BLOCK_OL_DETAIL*>(detail)->start : 0;
        p.ordered.push_back(block.detail);
        break;
      case MD_BLOCK_LI: {
        block.kind = PEACH_MARKDOWN_ITEM;
        const auto& li = *static_cast<MD_BLOCK_LI_DETAIL*>(detail);
        if (li.is_task) block.detail = li.task_mark == ' ' ? 0xfffffffeu : 0xffffffffu;
        else block.detail = p.ordered.back() ? p.ordered.back()++ : 0;
        break;
      }
      case MD_BLOCK_H: block.kind = PEACH_MARKDOWN_HEADING; block.detail = static_cast<MD_BLOCK_H_DETAIL*>(detail)->level; break;
      case MD_BLOCK_HR: block.kind = PEACH_MARKDOWN_RULE; break;
      case MD_BLOCK_CODE:
        block.kind = PEACH_MARKDOWN_CODE;
        block.language = attribute(static_cast<MD_BLOCK_CODE_DETAIL*>(detail)->lang);
        break;
      case MD_BLOCK_TABLE:
        block.kind = PEACH_MARKDOWN_TABLE;
        block.detail = static_cast<MD_BLOCK_TABLE_DETAIL*>(detail)->col_count;
        p.bodyRows = 0;
        break;
      case MD_BLOCK_THEAD: case MD_BLOCK_TBODY:
        block.kind = PEACH_MARKDOWN_TABLE_SECTION;
        p.body = type == MD_BLOCK_TBODY;
        block.detail = p.body;
        break;
      case MD_BLOCK_TR: block.kind = PEACH_MARKDOWN_TABLE_ROW; block.detail = p.body ? p.bodyRows++ : 0; break;
      case MD_BLOCK_TH: case MD_BLOCK_TD:
        block.kind = PEACH_MARKDOWN_TABLE_CELL;
        block.detail = static_cast<MD_BLOCK_TD_DETAIL*>(detail)->align | (type == MD_BLOCK_TH ? 0x100u : 0) |
            (p.body && p.blocks[p.parents.back()].detail % 2 ? 0x200u : 0);
        break;
      default: break;
    }
    p.parents.push_back(p.blocks.size());
    p.inlineTargets.push_back(-1);
    p.blocks.push_back(std::move(block));
    return 0;
  }

  static int leaveBlock(MD_BLOCKTYPE type, void*, void* user) {
    auto& p = *static_cast<Parser*>(user);
    if (type == MD_BLOCK_DOC) {
      p.flushFloating();
      return 0;
    }
    if (type == MD_BLOCK_CODE) {
      const int parent = p.parents.back();
      highlight(p.blocks[parent]);
      auto runs = std::move(p.blocks[parent].runs);
      Block line;
      line.kind = PEACH_MARKDOWN_CODE_LINE;
      line.parent = parent;
      line.depth = p.blocks[parent].depth + 1;
      for (auto& run : runs) {
        size_t at = 0;
        while (at < run.text.size()) {
          const size_t newline = run.text.find('\n', at);
          const size_t end = newline == std::string::npos ? run.text.size() : newline;
          if (end > at) line.runs.push_back({run.text.substr(at, end - at), {}, run.format, run.token, false});
          if (newline != std::string::npos) {
            p.blocks.push_back(line);
            line.runs.clear();
          }
          at = end + 1;
        }
      }
      if (!line.runs.empty()) p.blocks.push_back(std::move(line));
    }
    if (type == MD_BLOCK_P) {
      auto& block = p.blocks[p.parents.back()];
      const auto blank = [](const Run& run) { return !run.image && std::ranges::all_of(run.text, whitespace); };
      const auto floated = [](const Run& run) { return run.image && run.align; };
      const auto only = [&](auto&& kind) {
        return std::any_of(block.runs.begin(), block.runs.end(), kind) &&
            std::all_of(block.runs.begin(), block.runs.end(), [&](const Run& run) { return kind(run) || blank(run); });
      };
      if (only([](const Run& run) { return run.image && !run.align; })) {
        block.kind = PEACH_MARKDOWN_IMAGE;
        std::erase_if(block.runs, blank);
      } else if (only(floated) && p.parents.back() + 1 == static_cast<int>(p.blocks.size())) {
        std::erase_if(block.runs, blank);
        p.floating = std::move(block);
        p.blocks.pop_back();
      }
    }
    if (type == MD_BLOCK_UL || type == MD_BLOCK_OL) p.ordered.pop_back();
    p.parents.pop_back();
    p.inlineTargets.pop_back();
    return 0;
  }

  static int enterSpan(MD_SPANTYPE type, void* detail, void* user) {
    auto& p = *static_cast<Parser*>(user);
    Run run = p.spans.back();
    if (type == MD_SPAN_EM) run.format |= Italic;
    if (type == MD_SPAN_STRONG) run.format |= Bold;
    if (type == MD_SPAN_DEL) run.format |= Strike;
    if (type == MD_SPAN_CODE) run.format |= Code;
    if (type == MD_SPAN_A) { run.format |= Link; run.target = attribute(static_cast<MD_SPAN_A_DETAIL*>(detail)->href); }
    if (type == MD_SPAN_IMG) {
      if (!p.images) {
        run.image = true;
        run.target = attribute(static_cast<MD_SPAN_IMG_DETAIL*>(detail)->src);
        run.text.clear();
        p.blocks[p.content()].runs.push_back(run);
      }
      ++p.images;
    }
    p.spans.push_back(std::move(run));
    return 0;
  }

  static int leaveSpan(MD_SPANTYPE type, void*, void* user) {
    auto& p = *static_cast<Parser*>(user);
    if (type == MD_SPAN_IMG) --p.images;
    p.spans.pop_back();
    return 0;
  }

  static int text(MD_TEXTTYPE type, const MD_CHAR* text, MD_SIZE len, void* user) {
    auto& p = *static_cast<Parser*>(user);
    const std::string_view value(text, len);
    if (type == MD_TEXT_HTML && value.size() > 5 && value.starts_with("<img") &&
        !p.images && !(p.spans.back().format & Link)) {
      auto& block = p.blocks[p.content()];
      Run image;
      if (block.kind == PEACH_MARKDOWN_PARAGRAPH && htmlImage(value, image)) {
        image.format = p.spans.back().format;
        block.runs.push_back(std::move(image));
        return 0;
      }
    }
    if (type == MD_TEXT_ENTITY) p.add(entity(value));
    else if (type == MD_TEXT_NULLCHAR) p.add("\xef\xbf\xbd");
    else if (type == MD_TEXT_BR) p.add("\n");
    else if (type == MD_TEXT_SOFTBR) p.add(" ");
    else p.add({text, len});
    return 0;
  }
};
char listMark(std::string_view s) {
  if (s.size() >= 2 && (s[0] == '-' || s[0] == '+' || s[0] == '*') && space(s[1])) return s[0];
  size_t at = 0;
  while (at < s.size() && at < 9 && s[at] >= '0' && s[at] <= '9') ++at;
  if (at && at + 1 < s.size() && (s[at] == '.' || s[at] == ')') && space(s[at + 1])) return s[at];
  return 0;
}
bool heading(std::string_view s) {
  size_t n = 0;
  while (n < s.size() && s[n] == '#') ++n;
  return n && n <= 6 && (n == s.size() || space(s[n]));
}

// a pending image is opaque to emphasis repair until its outer delimiter closes
size_t imageEnd(std::string_view image) {
  size_t end = 2;
  unsigned brackets = 1;
  for (; end < image.size() && brackets; ++end) {
    const char c = image[end];
    if (c == '\\' && end + 1 < image.size() && std::ispunct(static_cast<unsigned char>(image[end + 1]))) ++end;
    else if (c == '[') ++brackets;
    else if (c == ']') --brackets;
  }
  if (end == image.size()) return std::string_view::npos;
  if (image[end] != '(') return 0;
  ++end;
  while (end < image.size() && whitespace(image[end])) ++end;
  const bool angle = end < image.size() && image[end] == '<';
  if (angle) ++end;
  unsigned parens = 0;
  for (; end < image.size(); ++end) {
    const char c = image[end];
    if (c == '\\' && end + 1 < image.size() && std::ispunct(static_cast<unsigned char>(image[end + 1]))) {
      ++end;
      continue;
    }
    if (angle) {
      if (c == '>') { ++end; break; }
      if (c == '\n' || c == '<') return 0;
    } else if (c == '(') {
      if (++parens > 32) return 0;
    } else if (c == ')') {
      if (!parens) return end + 1;
      --parens;
    } else if (whitespace(c)) {
      if (parens) return 0;
      break;
    }
  }
  const size_t destination = end;
  while (end < image.size() && whitespace(image[end])) ++end;
  if (end != destination && end < image.size() &&
      (image[end] == '"' || image[end] == '\'' || image[end] == '(')) {
    const char close = image[end] == '(' ? ')' : image[end];
    for (++end; end < image.size(); ++end) {
      if (image[end] == '\\' && end + 1 < image.size() && std::ispunct(static_cast<unsigned char>(image[end + 1]))) ++end;
      else if (image[end] == close) { ++end; break; }
    }
    while (end < image.size() && whitespace(image[end])) ++end;
  }
  if (end == image.size()) return std::string_view::npos;
  return image[end] == ')' ? end + 1 : 0;
}
}

std::string repairTail(std::string_view source) {
  std::string repaired(source);
  std::vector<std::string> open;
  size_t code = 0, fenceLength = 0;
  size_t tag = std::string_view::npos;
  size_t paragraph = 0, paragraphEnd = 0;
  char fence = 0;
  for (size_t at = 0; at < source.size();) {
    if (at == 0 || source[at - 1] == '\n') {
      size_t start = at;
      while (start < source.size() && source[start] == ' ' && start - at < 3) ++start;
      if (start < source.size() && source[start] == '\n') paragraph = start + 1;
      size_t end = start;
      if (start < source.size() && (source[start] == '`' || source[start] == '~'))
        while (end < source.size() && source[end] == source[start]) ++end;
      if (end - start >= 3) {
        const auto newline = source.find('\n', end);
        const auto rest = source.substr(end, newline == std::string_view::npos ? newline : newline - end);
        const bool closesFence = fence && fence == source[start] && end - start >= fenceLength && trim(rest).empty();
        const bool opensFence = !fence && (source[start] != '`' || rest.find('`') == std::string_view::npos);
        if (closesFence || opensFence) {
          fenceLength = end - start;
          fence = fence ? 0 : source[start];
          at = newline == std::string_view::npos ? source.size() : newline + 1;
          continue;
        }
      }
    }
    if (fence) { ++at; continue; }
    if (source[at] == '\\' && !code) { at += 2; continue; }
    const char c = source[at];
    if (!code && c == '!' && at + 1 < source.size() && source[at + 1] == '[') {
      if (at >= paragraphEnd) {
        paragraphEnd = source.find('\n', at);
        while (paragraphEnd != std::string_view::npos) {
          const auto next = source.find('\n', paragraphEnd + 1);
          if (next != std::string_view::npos &&
              trim(source.substr(paragraphEnd + 1, next - paragraphEnd - 1)).empty()) break;
          paragraphEnd = next;
        }
      }
      const auto end = imageEnd(source.substr(at, paragraphEnd - at));
      if (end == std::string_view::npos && paragraphEnd == std::string_view::npos)
        return repairTail(source.substr(0, at));
      if (end && end != std::string_view::npos) { at += end; continue; }
    }
    if (!code && c == '<' && source.substr(at, 4) == "<img") tag = at;
    if (c == '`') {
      size_t end = at + 1;
      while (end < source.size() && source[end] == c) ++end;
      const size_t length = end - at;
      if (!code) code = length;
      else if (code == length) code = 0;
      at = end;
      continue;
    }
    if (code || (c != '*' && c != '_' && c != '~')) { ++at; continue; }
    size_t end = at + 1;
    while (end < source.size() && source[end] == c) ++end;
    const auto mark = std::string(source.substr(at, end - at));
    const bool before = at && !space(source[at - 1]) && source[at - 1] != '\n';
    const bool after = end < source.size() && !space(source[end]) && source[end] != '\n';
    if (!open.empty() && open.back() == mark && before) open.pop_back();
    // a run that ends the stream is a delimiter still being typed: hold it back
    else if (end == source.size()) return repairTail(source.substr(0, at));
    else if (after && (c != '_' || !before) && (c != '~' || mark.size() == 2)) open.push_back(mark);
    at = end;
  }
  if (!fence && tag != std::string_view::npos && tag >= paragraph &&
      source.find('>', tag) == std::string_view::npos)
    return repairTail(source.substr(0, tag));
  size_t end = repaired.size();
  while (end && (space(repaired[end - 1]) || repaired[end - 1] == '\n')) --end;
  repaired.resize(end);
  if (code) repaired.append(code, '`');
  for (auto it = open.rbegin(); it != open.rend(); ++it) repaired += *it;
  repaired += source.substr(end);
  return repaired;
}

bool parse(std::string_view source, std::vector<Block>& blocks, bool streaming) {
  const std::string repaired = streaming ? repairTail(source) : std::string();
  if (streaming) source = repaired;
  if (source.size() > std::numeric_limits<MD_SIZE>::max()) return false;
  Parser p{blocks};
  const unsigned flags = MD_DIALECT_GITHUB | MD_FLAG_NOHTMLBLOCKS | (streaming ? MD_FLAG_PROGRESSIVE_TABLES : 0);
  const MD_PARSER parser{0, flags, Parser::enterBlock, Parser::leaveBlock,
      Parser::enterSpan, Parser::leaveSpan, Parser::text, nullptr, nullptr};
  return md_parse(source.data(), source.size(), &parser, &p) == 0;
}

size_t utf8Prefix(std::string_view s) {
  size_t at = 0;
  while (at < s.size()) {
    const auto c = static_cast<unsigned char>(s[at]);
    const unsigned n = c < 0x80 ? 1 : c >= 0xc2 && c <= 0xdf ? 2 : c >= 0xe0 && c <= 0xef ? 3 : c >= 0xf0 && c <= 0xf4 ? 4 : 0;
    if (!n) return SIZE_MAX;
    for (unsigned i = 1; i < n; ++i) {
      if (at + i == s.size()) return at;
      const auto d = static_cast<unsigned char>(s[at + i]);
      if ((d & 0xc0) != 0x80) return SIZE_MAX;
      if (i == 1 && ((c == 0xe0 && d < 0xa0) || (c == 0xed && d >= 0xa0) ||
          (c == 0xf0 && d < 0x90) || (c == 0xf4 && d >= 0x90))) return SIZE_MAX;
    }
    at += n;
  }
  return at;
}

std::vector<size_t> Framer::scan(std::string_view source) {
  std::vector<size_t> cuts;
  const auto cut = [&](size_t at) {
    if (at > start) cuts.push_back(at);
    start = at; blank = 0; fence = 0; list = 0; quote = false; indented = false; fenceSeals = false;
    floating = false;
  };
  while (scanned < source.size()) {
    const size_t end = source.find('\n', scanned);
    if (end == std::string_view::npos) break;
    const auto raw = source.substr(scanned, end - scanned);
    auto line = trim(raw);
    const size_t indent = raw.find_first_not_of(" \t\r");
    const bool atRoot = indent != std::string_view::npos && indent < 4 && (raw.empty() || raw[0] != '\t');
    const bool hasIndent = indent != std::string_view::npos && (indent > 0 || raw[0] == '\t');
    if (fence) {
      size_t n = 0;
      while (n < line.size() && line[n] == fence) ++n;
      if (atRoot && n >= fenceLength && trim(line.substr(n)).empty()) {
        if (fenceSeals) cut(end + 1);
        else fence = 0;
      }
      scanned = end + 1;
      continue;
    }
    if (line.empty()) {
      if (!blank) blank = scanned + 1;
      scanned = end + 1;
      continue;
    }
    const char marker = atRoot ? listMark(line) : 0;
    const bool quoted = atRoot && line.front() == '>';
    const bool newParagraph = blank || scanned == start;
    if (blank) {
      const bool continuation = (list && (marker || hasIndent)) || (quote && quoted) || (indented && !atRoot);
      if (!continuation && !floating) cut(scanned);
      blank = 0;
    }
    // keep a standalone float with the paragraph that follows it
    if ((newParagraph || floating) && atRoot && line.starts_with("<img")) {
      std::vector<Block> blocks;
      floating = parse(line, blocks) && blocks.size() == 1 &&
          std::all_of(blocks.front().runs.begin(), blocks.front().runs.end(),
                      [](const Run& run) { return run.image && run.align; });
    } else floating = false;
    const bool atStart = scanned == start;
    const bool interrupt = atRoot && !quoted && heading(line);
    size_t fenceCount = 0;
    if (atRoot && (line.front() == '`' || line.front() == '~'))
      while (fenceCount < line.size() && line[fenceCount] == line.front()) ++fenceCount;
    const bool opensFence = fenceCount >= 3 &&
        (line.front() != '`' || line.substr(fenceCount).find('`') == std::string_view::npos);
    if (!atStart && !quote && !list && (interrupt || opensFence)) cut(scanned);
    if (opensFence) {
      fence = line.front(); fenceLength = fenceCount; fenceSeals = !quote && !list;
    }
    else if (interrupt && !quote && !list) cut(end + 1);
    else {
      if (marker) list = marker;
      if (quoted) quote = true;
      if (scanned == start) indented = !atRoot;
    }
    scanned = end + 1;
  }
  return cuts;
}
}
#pragma clang attribute pop
