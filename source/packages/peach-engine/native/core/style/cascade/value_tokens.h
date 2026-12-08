#ifndef PEACH_CORE_ABI_CSS_VALUE_TOKENS_H_
#define PEACH_CORE_ABI_CSS_VALUE_TOKENS_H_

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace peach::css {

class AtomTable;
struct Token;

enum class ValueTokenKind : uint8_t {
  Ident, Function, Hash, String, Url, Delim, Number, Percentage, Dimension,
  Whitespace, Comma, Colon, Semicolon, OpenParen, CloseParen, OpenSquare,
  CloseSquare, OpenBrace, CloseBrace, AtKeyword, UnicodeRange,
};

struct ValueToken {
  ValueTokenKind kind;
  std::string text;
  double number = 0;
  std::string spelling{};

  bool operator==(const ValueToken&) const = default;
};

using ValueTokens = std::vector<ValueToken>;
using ValueView = std::span<const ValueToken>;

std::optional<ValueTokens> tokenizeValue(std::string_view source);
bool tokenizeValue(std::string_view source, ValueTokens& tokens);
enum class NumericRetokenize { Other, Unchanged, Changed };
NumericRetokenize retokenizeNumericValue(std::string_view source, ValueTokens& tokens);
std::optional<ValueTokens> valueFromRuleTokens(std::span<const Token>, const AtomTable&);
ValueView trimValue(ValueView value);
size_t valueSeparator(ValueView value, ValueTokenKind kind, std::string_view delim = {});
std::string serializeValue(ValueView value);
struct FontFamilyName {
  std::string name;
  bool identifier;
};
std::vector<FontFamilyName> fontFamilyNames(std::string_view list);
uint64_t valueHash(ValueView value);
bool cssEqual(std::string_view left, std::string_view right);

}  // namespace peach::css

#endif
