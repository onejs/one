// off the paint path: compiled for size in every build, as the gpu builds already are (the cpu build is -O3)
#pragma clang attribute push (__attribute__((minsize)), apply_to = function)
#include "parser.h"
#include <algorithm>

namespace peach::markdown {
namespace {

enum : uint16_t {
  kHash = 1 << 0,
  kSlash = 1 << 1,
  kDash = 1 << 2,
  kTick = 1 << 3,
  kJsx = 1 << 4,
  kCi = 1 << 5,
  kJson = 1 << 6,
  kCss = 1 << 7,
  kMarkup = 1 << 8,
  kYaml = 1 << 9,
  kDiff = 1 << 10,
};

struct Spec { const char* names; uint16_t flags; };

static constexpr Spec kSpecs[] = {
    {"ts tsx js jsx typescript javascript", kSlash | kTick | kJsx},
    {"swift rust rs c cpp c++ objc kt kotlin java go zig", kSlash | kTick},
    {"py python rb ruby", kHash},
    {"sh bash zsh shell", kHash | kTick},
    {"json jsonc", kSlash | kJson},
    {"css scss", kSlash | kCss},
    {"html xml svg", kMarkup},
    {"sql", kDash | kCi},
    {"yaml yml toml", kHash | kYaml},
    {"diff patch", kDiff},
};

static constexpr const char* kKw =
    "and as async await break case catch class const continue create def default defer delete do done drop else end enum export extends false fi fn for from fun func function go guard if impl import in insert interface is join let local match mod mut new nil none not null on or order override primary private protected protocol pub public readonly return select self set static struct super switch table then this throw trait true try type undefined update use using val values var void where while with yield";
static constexpr const char* kBool = "true false null yes no";
static constexpr const char* kTy =
    "any bool boolean char double f32 f64 float i32 i64 int int32 int64 long never number object size_t str string text u8 u16 u32 u64 uint uint32 uint64 unknown usize void";

static inline unsigned char low(unsigned char c) { return (c >= 'A' && c <= 'Z') ? static_cast<unsigned char>(c + 32) : c; }
static inline bool id0(unsigned char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_' || c == '$' || c >= 0x80; }
static inline bool id1(unsigned char c) { return id0(c) || (c >= '0' && c <= '9'); }

bool has(const char* w, size_t len, const char* list, bool ci) {
  for (const char* p = list; *p;) {
    const char* s = p;
    while (*p && *p != ' ') ++p;
    if (static_cast<size_t>(p - s) == len) {
      size_t i = 0;
      while (i < len && (ci ? low(static_cast<unsigned char>(w[i])) : static_cast<unsigned char>(w[i])) == static_cast<unsigned char>(s[i])) ++i;
      if (i == len) return true;
    }
    if (*p == ' ') ++p;
  }
  return false;
}

bool inSet(char c, const char* s) {
  for (; *s; ++s) if (*s == c) return true;
  return false;
}

}  // namespace

void highlight(Block& block) {
  size_t lLen = 0;
  while (lLen < block.language.size() && !inSet(block.language[lLen], " \t{")) ++lLen;
  uint16_t f = 0;
  for (const auto& s : kSpecs) if (has(block.language.data(), lLen, s.names, true)) { f = s.flags; break; }
  if (!f) return;

  std::string text;
  for (const auto& r : block.runs) text += r.text;
  block.runs.clear();
  const size_t n = text.size();
  const char* kw = (f & (kJson | kYaml | kCss)) ? kBool : kKw;
  const bool ci = (f & (kCi | kHash)) != 0;
  int brace = 0;
  bool line0 = true, dot = false, fn = false, angle = false, inTag = false;

  for (size_t a = 0; a < n;) {
    const size_t s = a;
    const unsigned char c = static_cast<unsigned char>(text[a]);
    uint32_t tok = Plain;

    if (f & kDiff) {
      while (a < n && text[a] != '\n') ++a;
      if (a < n) ++a;
      if (c == '@' && s + 1 < a && text[s + 1] == '@') tok = Attribute;
      else if ((c == '+' || c == '-') && s + 2 < a && text[s + 1] == static_cast<char>(c) && text[s + 2] == static_cast<char>(c)) tok = Keyword;
      else if (c == '+') tok = Inserted;
      else if (c == '-') tok = Deleted;
    } else if (c <= ' ') {
      while (a < n && static_cast<unsigned char>(text[a]) <= ' ') { if (text[a] == '\n') line0 = true; ++a; }
    } else if (((f & kHash) && c == '#') ||
               ((f & kSlash) && c == '/' && a + 1 < n && text[a + 1] == '/') ||
               ((f & kDash) && c == '-' && a + 1 < n && text[a + 1] == '-')) {
      while (a < n && text[a] != '\n') ++a;
      tok = Comment;
      line0 = false;
    } else if ((f & (kSlash | kDash)) && c == '/' && a + 1 < n && text[a + 1] == '*') {
      a += 2;
      while (a + 1 < n && !(text[a] == '*' && text[a + 1] == '/')) ++a;
      a = std::min(a + 2, n);
      tok = Comment;
      line0 = false;
    } else if ((f & kMarkup) && !inTag && c == '<' && a + 3 < n && text[a + 1] == '!' && text[a + 2] == '-') {
      a += 4;
      while (a + 2 < n && !(text[a] == '-' && text[a + 1] == '-' && text[a + 2] == '>')) ++a;
      a = std::min(a + 3, n);
      tok = Comment;
    } else if (c == '"' || c == '\'' || ((f & kTick) && c == '`')) {
      ++a;
      while (a < n) {
        if (text[a] == '\\') { a = std::min(a + 2, n); continue; }
        if (text[a] == static_cast<char>(c)) { ++a; break; }
        ++a;
      }
      size_t p = a;
      while ((f & kJson) && p < n && text[p] == ' ') ++p;
      tok = ((f & kJson) && p < n && text[p] == ':') ? Property : String;
      line0 = dot = fn = angle = false;
    } else if (c == '#' || c == '@' || ((f & kHash) && c == '$')) {
      ++a;
      if (c == '#' && a < n && (text[a] == '[' || text[a] == '!')) {
        while (a < n && text[a] != ']') ++a;
        if (a < n) ++a;
        tok = Attribute;
      } else {
        while (a < n && (id1(static_cast<unsigned char>(text[a])) || text[a] == '-')) ++a;
        tok = (f & kCss) ? (c == '@' ? Keyword : brace > 0 ? Number : Tag) : (c == '#' ? Keyword : Attribute);
      }
      line0 = dot = fn = angle = false;
    } else if ((f & kCss) && c == '.' && brace == 0 && a + 1 < n && (id0(static_cast<unsigned char>(text[a + 1])) || text[a + 1] == '-')) {
      while (++a < n && (id1(static_cast<unsigned char>(text[a])) || text[a] == '-')) {}
      tok = Tag;
      line0 = false;
    } else if (c >= '0' && c <= '9') {
      while (++a < n && (id1(static_cast<unsigned char>(text[a])) || text[a] == '.' || text[a] == '%')) {}
      tok = Number;
      line0 = dot = fn = angle = false;
    } else if (id0(c) || ((f & kCss) && c == '-' && a + 1 < n && text[a + 1] == '-')) {
      const bool dash = (f & (kCss | kYaml | kMarkup)) != 0;
      while (++a < n && (id1(static_cast<unsigned char>(text[a])) || (dash && text[a] == '-'))) {}
      const char* w = text.data() + s;
      const size_t wl = a - s;
      size_t p = a;
      while (p < n && (text[p] == ' ' || text[p] == '\t')) ++p;

      if (f & kMarkup) tok = inTag ? (angle ? Tag : Attribute) : Plain;
      else if (f & kCss) tok = (w[0] == '-') ? Attribute : (p < n && text[p] == '(') ? Function : (brace > 0 && p < n && text[p] == ':') ? Property : brace == 0 ? Tag : has(w, wl, kw, false) ? Keyword : Plain;
      else if (f & kYaml) tok = (line0 && p < n && (text[p] == ':' || text[p] == '=')) ? Property : (has(w, wl, kw, false) ? Keyword : String);
      else if ((f & kJsx) && angle) tok = Tag;
      else if (has(w, wl, kw, ci)) tok = Keyword;
      else if (fn || (p < n && text[p] == '(')) tok = Function;
      else if (has(w, wl, kTy, ci) || (wl >= 2 && w[0] >= 'A' && w[0] <= 'Z' && w[1] >= 'a' && w[1] <= 'z')) tok = Type;
      else if (dot) tok = Property;
      else if ((f & kJsx) && p < n && text[p] == '=' && (p + 1 >= n || text[p + 1] != '=')) tok = Attribute;

      line0 = dot = angle = false;
      fn = has(w, wl, "function fn func def fun", false);
    } else if ((f & (kJsx | kMarkup)) && c == '<') {
      ++a;
      if (a < n && (text[a] == '/' || text[a] == '!')) ++a;
      angle = a < n && id0(static_cast<unsigned char>(text[a]));
      if (f & kMarkup) inTag = true;
      tok = (angle || (f & kMarkup)) ? Punctuation : Operator;
      line0 = dot = fn = false;
    } else if ((f & kMarkup) && inTag && c == '>') {
      ++a;
      inTag = angle = false;
      tok = Punctuation;
    } else {
      if (c == '{') ++brace;
      else if (c == '}' && brace > 0) --brace;
      ++a;
      line0 = fn = angle = false;
      dot = (c == '.');
      if (inSet(static_cast<char>(c), "{}()[],;.:")) tok = Punctuation;
      else if (inSet(static_cast<char>(c), "=+-*/%!&|^~<>?")) tok = Operator;
    }

    if (!block.runs.empty() && block.runs.back().token == tok) block.runs.back().text.append(text, s, a - s);
    else block.runs.push_back({text.substr(s, a - s), {}, Code, tok, false});
  }
}

}  // namespace peach::markdown
#pragma clang attribute pop
