#include "value_tokens.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cstdlib>

namespace peach::css {
namespace {

using Kind = ValueTokenKind;

constexpr bool digit(char c) { return c >= '0' && c <= '9'; }
constexpr bool newline(char c) { return c == '\n' || c == '\r' || c == '\f'; }
constexpr bool space(char c) { return c == ' ' || c == '\t' || newline(c); }
constexpr char lower(char c) { return c >= 'A' && c <= 'Z' ? c + ('a' - 'A') : c; }
constexpr bool nameStart(char c) {
  return (lower(c) >= 'a' && lower(c) <= 'z') || c == '_' || static_cast<unsigned char>(c) >= 0x80;
}
constexpr bool nameCode(char c) { return nameStart(c) || c == '-' || digit(c); }
constexpr unsigned hex(char c) {
  if (digit(c)) return c - '0';
  if (lower(c) >= 'a' && lower(c) <= 'f') return lower(c) - 'a' + 10;
  return 16;
}

double decimalRatio(uint64_t numerator, uint64_t divisor) {
  using Wide = unsigned __int128;
  int exponent = int(std::bit_width(numerator)) - int(std::bit_width(divisor));
  const bool below = exponent < 0 ? (Wide(numerator) << -exponent) < divisor
                                  : numerator < (Wide(divisor) << exponent);
  exponent -= below;
  const int shift = 52 - exponent;
  const Wide scaled = shift >= 0 ? Wide(numerator) << shift : numerator;
  const Wide denominator = shift < 0 ? Wide(divisor) << -shift : divisor;
  uint64_t rounded = scaled / denominator;
  const Wide remainder = (scaled - rounded * denominator) * 2;
  rounded += remainder > denominator || (remainder == denominator && (rounded & 1));
  // the implicit leading bit adds one to the stored exponent.
  return std::bit_cast<double>((uint64_t(exponent + 1022) << 52) + rounded);
}

double fastDecimalRatio(uint64_t numerator, int k, uint64_t divisor) {
  struct Reciprocal { uint64_t hi; int exp; };
  static constexpr std::array<Reciprocal, 19> reciprocals{{
    {0, 0},
    {0xccccccccccccccccULL, 4},
    {0xa3d70a3d70a3d70aULL, 7},
    {0x83126e978d4fdf3bULL, 10},
    {0xd1b71758e219652bULL, 14},
    {0xa7c5ac471b478423ULL, 17},
    {0x8637bd05af6c69b5ULL, 20},
    {0xd6bf94d5e57a42bcULL, 24},
    {0xabcc77118461cefcULL, 27},
    {0x89705f4136b4a597ULL, 30},
    {0xdbe6fecebdedd5beULL, 34},
    {0xafebff0bcb24aafeULL, 37},
    {0x8cbccc096f5088cbULL, 40},
    {0xe12e13424bb40e13ULL, 44},
    {0xb424dc35095cd80fULL, 47},
    {0x901d7cf73ab0acd9ULL, 50},
    {0xe69594bec44de15bULL, 54},
    {0xb877aa3236a4b449ULL, 57},
    {0x9392ee8e921d5d07ULL, 60},
  }};
  using Wide = unsigned __int128;
  const auto& r = reciprocals[k];
  const int lz = std::countl_zero(numerator);
  const uint64_t norm = numerator << lz;
  const Wide prod = Wide(norm) * Wide(r.hi);
  const uint64_t hi = uint64_t(prod >> 64);
  const uint64_t lo = uint64_t(prod);
  const int msb = int(hi >> 63);
  const int shift = 10 + msb;
  const uint64_t mask = (uint64_t(1) << shift) - 1;
  const uint64_t half = uint64_t(1) << (shift - 1);
  const uint64_t frac = hi & mask;
  if (frac != half && frac != half - 1 && (lo <= UINT64_MAX - norm || frac != mask)) {
    const uint64_t rounded = (hi >> shift) + (frac > half);
    const int exponent = 63 + msb - lz - r.exp;
    return std::bit_cast<double>((uint64_t(exponent + 1022) << 52) + rounded);
  }
  return decimalRatio(numerator, divisor);
}

void appendCodePoint(std::string& output, uint32_t code) {
  if (!code || code > 0x10ffff || (code >= 0xd800 && code <= 0xdfff)) code = 0xfffd;
  if (code <= 0x7f) {
    output.push_back(static_cast<char>(code));
    return;
  }
  const unsigned bytes = code <= 0x7ff ? 2 : code <= 0xffff ? 3 : 4;
  output.push_back(static_cast<char>((0xff << (8 - bytes)) | (code >> (6 * (bytes - 1)))));
  for (unsigned n = bytes - 1; n > 0; --n)
    output.push_back(static_cast<char>(0x80 | ((code >> (6 * (n - 1))) & 0x3f)));
}

Kind closer(Kind kind) {
  switch (kind) {
    case Kind::Function:
    case Kind::OpenParen: return Kind::CloseParen;
    case Kind::OpenSquare: return Kind::CloseSquare;
    case Kind::OpenBrace: return Kind::CloseBrace;
    default: return kind;
  }
}

class Tokenizer {
 public:
  explicit Tokenizer(std::string_view source) : source_(source) {}

  bool run(ValueTokens& tokens) {
    tokens.clear();
    std::array<Kind, 8> localCloses;
    std::vector<Kind> overflowCloses;
    size_t depth = 0;
    while (position_ < source_.size()) {
      if (peek() == '/' && peek(1) == '*') {
        const size_t end = source_.find("*/", position_ + 2);
        position_ = end == source_.npos ? source_.size() : end + 2;
        continue;
      }
      const size_t start = position_;
      auto token = next();
      if (!token) return false;
      const Kind kind = token->kind;
      const Kind close = closer(kind);
      if (kind != close) {
        if (depth < localCloses.size()) localCloses[depth] = close;
        else overflowCloses.push_back(close);
        ++depth;
      } else if (kind == Kind::CloseParen || kind == Kind::CloseSquare || kind == Kind::CloseBrace) {
        if (!depth) return false;
        if (--depth < localCloses.size()) {
          if (localCloses[depth] != kind) return false;
        } else {
          if (overflowCloses.back() != kind) return false;
          overflowCloses.pop_back();
        }
      }
      token->spelling = source_.substr(start, position_ - start);
      tokens.push_back(std::move(*token));
    }
    if (depth) return false;
    const auto trimmed = trimValue(tokens);
    if (trimmed.empty()) tokens.clear();
    else {
      const auto start = trimmed.data() - tokens.data();
      tokens.resize(start + trimmed.size());
      tokens.erase(tokens.begin(), tokens.begin() + start);
    }
    return true;
  }

  NumericRetokenize retokenize(ValueTokens& tokens) {
    struct NumberChange {
      size_t index;
      std::string_view spelling;
      double number;
    };
    std::array<NumberChange, 8> numbers;
    size_t count = 0;
    while (space(peek())) ++position_;
    for (size_t index = 0; index < tokens.size(); ++index) {
      const auto& token = tokens[index];
      switch (token.kind) {
        case Kind::Function: case Kind::CloseParen: case Kind::Whitespace: case Kind::Comma:
          if (!source_.substr(position_).starts_with(token.spelling)) return NumericRetokenize::Other;
          position_ += token.spelling.size();
          break;
        case Kind::Number: case Kind::Dimension: case Kind::Percentage: {
          if (count == numbers.size() || !startsNumber()) return NumericRetokenize::Other;
          const size_t start = position_;
          const double value = parseNumber();
          if (token.kind == Kind::Dimension) {
            if (!ident()) return NumericRetokenize::Other;
            if (!escape() && source_.substr(position_).starts_with(token.text) &&
                !nameCode(peek(token.text.size())) && !escape(token.text.size())) {
              position_ += token.text.size();
            } else if (name() != token.text) {
              return NumericRetokenize::Other;
            }
          } else if (token.kind == Kind::Percentage) {
            if (peek() != '%') return NumericRetokenize::Other;
            ++position_;
          } else if (ident() || peek() == '%') {
            return NumericRetokenize::Other;
          }
          if (position_ != source_.size() && !space(peek()) && peek() != ',' && peek() != ')')
            return NumericRetokenize::Other;
          const auto spelling = source_.substr(start, position_ - start);
          if (spelling != token.spelling) numbers[count++] = {index, spelling, value};
          break;
        }
        default: return NumericRetokenize::Other;
      }
    }
    while (space(peek())) ++position_;
    if (position_ != source_.size()) return NumericRetokenize::Other;
    for (const auto& change : std::span(numbers).first(count)) {
      auto& token = tokens[change.index];
      token.number = change.number;
      token.spelling = change.spelling;
    }
    return count ? NumericRetokenize::Changed : NumericRetokenize::Unchanged;
  }

 private:
  char peek(size_t ahead = 0) const {
    return position_ + ahead < source_.size() ? source_[position_ + ahead] : '\0';
  }

  bool escape(size_t ahead = 0) const {
    return peek(ahead) == '\\' && position_ + ahead + 1 < source_.size() && !newline(peek(ahead + 1));
  }

  bool ident() const {
    if (peek() == '-') return nameStart(peek(1)) || peek(1) == '-' || escape(1);
    return nameStart(peek()) || escape();
  }

  void consumeEscape(std::string& text) {
    ++position_;
    if (hex(peek()) == 16) {
      if (peek() == '\0') appendCodePoint(text, 0xfffd);
      else text.push_back(peek());
      ++position_;
      return;
    }
    uint32_t code = 0;
    for (unsigned count = 0; count < 6 && hex(peek()) != 16; ++count) {
      code = 16 * code + hex(peek());
      ++position_;
    }
    if (space(peek())) {
      if (peek() == '\r' && peek(1) == '\n') ++position_;
      ++position_;
    }
    appendCodePoint(text, code);
  }

  std::string name() {
    std::string result;
    for (;;) {
      const size_t start = position_;
      while (nameCode(peek())) ++position_;
      result.append(source_.substr(start, position_ - start));
      if (!escape()) return result;
      consumeEscape(result);
    }
  }

  std::optional<ValueToken> string() {
    const char quote = source_[position_++];
    std::string result;
    while (position_ < source_.size()) {
      if (peek() == quote) {
        ++position_;
        break;
      }
      if (newline(peek())) return {};
      if (escape()) consumeEscape(result);
      else if (peek() == '\\') {
        ++position_;
        if (peek() == '\r' && peek(1) == '\n') ++position_;
        if (newline(peek())) ++position_;
      } else if (peek() == '\0') {
        ++position_;
        appendCodePoint(result, 0xfffd);
      } else {
        result.push_back(source_[position_++]);
      }
    }
    return ValueToken{Kind::String, std::move(result)};
  }

  std::optional<ValueToken> url() {
    while (space(peek())) ++position_;
    std::string result;
    while (position_ < source_.size() && peek() != ')') {
      if (space(peek())) {
        while (space(peek())) ++position_;
        if (position_ != source_.size() && peek() != ')') return {};
        break;
      }
      if (peek() == '"' || peek() == '\'' || peek() == '(' ||
          (static_cast<unsigned char>(peek()) < 0x20 && peek() != '\0') || peek() == 0x7f)
        return {};
      if (peek() == '\\') {
        if (!escape()) return {};
        consumeEscape(result);
      } else if (peek() == '\0') {
        ++position_;
        appendCodePoint(result, 0xfffd);
      } else {
        result.push_back(source_[position_++]);
      }
    }
    if (peek() == ')') ++position_;
    return ValueToken{Kind::Url, std::move(result)};
  }

  bool startsNumber() const {
    const size_t ahead = peek() == '+' || peek() == '-' ? 1 : 0;
    return digit(peek(ahead)) || (peek(ahead) == '.' && digit(peek(ahead + 1)));
  }

  double parseNumber() {
    const bool negative = peek() == '-';
    const size_t start = position_ + (peek() == '+');
    if (peek() == '+' || negative) ++position_;
    uint64_t significand = 0;
    size_t digits = 0;
    const auto scanDigits = [&] {
      const char* first = source_.data() + position_;
      const char* cursor = first;
      const char* end = source_.data() + source_.size();
      while (cursor != end && digit(*cursor))
        significand = significand * 10 + (*cursor++ - '0');
      digits += cursor - first;
      position_ = cursor - source_.data();
    };
    scanDigits();
    size_t fraction = 0;
    if (peek() == '.' && digit(peek(1))) {
      const auto before = digits;
      ++position_;
      scanDigits();
      fraction = digits - before;
    }
    int exponent = 0;
    if (lower(peek()) == 'e') {
      const bool subtract = peek(1) == '-';
      const size_t sign = peek(1) == '+' || subtract ? 1 : 0;
      if (digit(peek(1 + sign))) {
        position_ += 1 + sign;
        while (digit(peek())) {
          exponent = std::min(1000, exponent * 10 + (source_[position_++] - '0'));
        }
        if (subtract) exponent = -exponent;
      }
    }
    constexpr std::array<double, 23> powers{
      1e0, 1e1, 1e2, 1e3, 1e4, 1e5, 1e6, 1e7, 1e8, 1e9, 1e10, 1e11,
      1e12, 1e13, 1e14, 1e15, 1e16, 1e17, 1e18, 1e19, 1e20, 1e21, 1e22,
    };
    const int power = digits <= 18 ? exponent - int(fraction) : 0;
    double value;
    if (digits <= 16 && significand <= (uint64_t(1) << 53) && std::abs(power) < int(powers.size())) {
      // both operands are exact, so one floating operation yields the rounded decimal.
      value = significand;
      if (power < 0) value /= powers[-power];
      else value *= powers[power];
      if (negative) value = -value;
    } else if (significand && digits <= 18 && power < 0 && power >= -18) {
      value = fastDecimalRatio(significand, -power, uint64_t(powers[-power]));
      if (negative) value = -value;
    } else {
      const std::string numeric(source_.substr(start, position_ - start));
      value = std::strtod(numeric.c_str(), nullptr);
    }
    return value;
  }

  ValueToken numeric() {
    const double value = parseNumber();
    if (ident()) return {Kind::Dimension, name(), value};
    if (peek() == '%') {
      ++position_;
      return {Kind::Percentage, {}, value};
    }
    return {Kind::Number, {}, value};
  }

  std::optional<ValueToken> next() {
    if (space(peek())) {
      do { ++position_; } while (space(peek()));
      return ValueToken{Kind::Whitespace, {}};
    }
    if (peek() == '<' || peek() == '-') {
      const auto rest = source_.substr(position_);
      if (rest.starts_with("<!--") || rest.starts_with("-->")) {
        const auto length = peek() == '<' ? 4 : 3;
        position_ += length;
        return ValueToken{Kind::Delim, std::string(rest.substr(0, length))};
      }
    }
    if (peek() == '"' || peek() == '\'') return string();
    if (startsNumber()) return numeric();
    if (ident()) {
      auto identifier = name();
      if (peek() != '(') return ValueToken{Kind::Ident, std::move(identifier)};
      ++position_;
      if (cssEqual(identifier, "url")) {
        size_t ahead = 0;
        while (space(peek(ahead))) ++ahead;
        if (peek(ahead) != '"' && peek(ahead) != '\'') return url();
      }
      return ValueToken{Kind::Function, std::move(identifier)};
    }
    const char c = source_[position_++];
    switch (c) {
      case '@':
        if (ident()) return ValueToken{Kind::AtKeyword, name()};
        break;
      case '#':
        if (nameCode(peek()) || escape()) return ValueToken{Kind::Hash, name()};
        break;
      case ',': return ValueToken{Kind::Comma, {}};
      case ':': return ValueToken{Kind::Colon, {}};
      case ';': return ValueToken{Kind::Semicolon, {}};
      case '(': return ValueToken{Kind::OpenParen, {}};
      case ')': return ValueToken{Kind::CloseParen, {}};
      case '[': return ValueToken{Kind::OpenSquare, {}};
      case ']': return ValueToken{Kind::CloseSquare, {}};
      case '{': return ValueToken{Kind::OpenBrace, {}};
      case '}': return ValueToken{Kind::CloseBrace, {}};
      default: break;
    }
    return ValueToken{Kind::Delim, std::string(1, c)};
  }

  std::string_view source_;
  size_t position_ = 0;
};

}  // namespace

std::optional<ValueTokens> tokenizeValue(std::string_view source) {
  ValueTokens tokens;
  if (!tokenizeValue(source, tokens)) return {};
  return tokens;
}

bool tokenizeValue(std::string_view source, ValueTokens& tokens) {
  if (source.find('\0') == source.npos) return Tokenizer(source).run(tokens);
  std::string normalized;
  for (char c : source) {
    if (c) normalized.push_back(c);
    else appendCodePoint(normalized, 0xfffd);
  }
  return Tokenizer(normalized).run(tokens);
}

NumericRetokenize retokenizeNumericValue(std::string_view source, ValueTokens& tokens) {
  if (source.find('\0') != source.npos) return NumericRetokenize::Other;
  return Tokenizer(source).retokenize(tokens);
}

bool cssEqual(std::string_view left, std::string_view right) {
  return left.size() == right.size() &&
    std::equal(left.begin(), left.end(), right.begin(), [](char a, char b) { return lower(a) == lower(b); });
}

ValueView trimValue(ValueView value) {
  while (!value.empty() && value.front().kind == Kind::Whitespace) value = value.subspan(1);
  while (!value.empty() && value.back().kind == Kind::Whitespace) value = value.first(value.size() - 1);
  return value;
}

size_t valueSeparator(ValueView value, Kind kind, std::string_view delim) {
  size_t depth = 0;
  for (size_t i = 0; i < value.size(); ++i) {
    const auto& token = value[i];
    if (!depth && token.kind == kind && (delim.empty() || delim == token.text)) return i;
    if (closer(token.kind) != token.kind) ++depth;
    if (token.kind == Kind::CloseParen || token.kind == Kind::CloseSquare || token.kind == Kind::CloseBrace) {
      if (!depth) return i;
      --depth;
    }
  }
  return value.size();
}

std::string serializeValue(ValueView value) {
  std::string result;
  for (const auto& token : value) result += token.spelling;
  return result;
}

std::vector<FontFamilyName> fontFamilyNames(std::string_view list) {
  const auto tokens = tokenizeValue(list);
  auto rest = tokens ? ValueView(*tokens) : ValueView{};
  std::vector<FontFamilyName> families;
  while (!rest.empty()) {
    const auto comma = valueSeparator(rest, Kind::Comma);
    const auto family = trimValue(rest.first(comma));
    rest = rest.subspan(std::min(comma + 1, rest.size()));
    std::string name;
    for (const auto& token : family) {
      if (token.kind == Kind::Whitespace) continue;
      if (!name.empty()) name.push_back(' ');
      name += token.text;
    }
    if (!name.empty())
      families.push_back({std::move(name), family.size() == 1 && family.front().kind == Kind::Ident});
  }
  return families;
}

uint64_t valueHash(ValueView value) {
  uint64_t hash = 14695981039346656037ull;
  const std::hash<std::string_view> strHash;
  for (const auto& token : value) {
    hash = (hash ^ static_cast<uint8_t>(token.kind)) * 1099511628211ull;
    hash = (hash ^ std::bit_cast<uint64_t>(token.number)) * 1099511628211ull;
    hash = (hash ^ token.text.size()) * 1099511628211ull;
    if (!token.text.empty()) hash = (hash ^ strHash(token.text)) * 1099511628211ull;
    hash = (hash ^ token.spelling.size()) * 1099511628211ull;
    if (!token.spelling.empty()) hash = (hash ^ strHash(token.spelling)) * 1099511628211ull;
  }
  return hash;
}

}  // namespace peach::css
