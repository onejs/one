#include "value_tokens.h"

#include "rule_set.h"
#include "value_properties.h"

namespace peach::css {

std::optional<ValueTokens> valueFromRuleTokens(std::span<const Token> tokens, const AtomTable& atoms) {
  using Native = ValueTokenKind;
  using Wire = TokenKind;
  ValueTokens result;
  result.reserve(tokens.size());
  for (const auto& token : tokens) {
    if (token.kind == Wire::Bad) return {};
    auto text = std::string(atoms.text(token.atom));
    auto raw = token.spelling ? std::string(atoms.text(token.spelling)) : std::string{};
    if (raw.empty()) {
      switch (token.kind) {
        case Wire::Function: raw = text + '('; break;
        case Wire::Hash: raw = '#' + text; break;
        case Wire::AtKeyword: raw = '@' + text; break;
        case Wire::Number:
        case Wire::Percentage:
        case Wire::Dimension:
          raw = cssNumber(token.number);
          if (token.kind == Wire::Dimension) raw += text;
          if (token.kind == Wire::Percentage) raw += '%';
          break;
        case Wire::String: raw = '"' + text + '"'; break;
        case Wire::Url: raw = "url(" + text + ')'; break;
        case Wire::Whitespace: raw = ' '; break;
        case Wire::Comma: raw = ','; break;
        case Wire::Colon: raw = ':'; break;
        case Wire::Semicolon: raw = ';'; break;
        case Wire::OpenSquare: raw = '['; break;
        case Wire::CloseSquare: raw = ']'; break;
        case Wire::OpenRound: raw = '('; break;
        case Wire::CloseRound: raw = ')'; break;
        case Wire::OpenCurly: raw = '{'; break;
        case Wire::CloseCurly: raw = '}'; break;
        default: raw = text; break;
      }
    }
    static constexpr Native kinds[]{
      Native::Delim, Native::Ident, Native::Function, Native::Hash, Native::String, Native::Url,
      Native::Delim, Native::Number, Native::Percentage, Native::Dimension, Native::Whitespace,
      Native::Comma, Native::Colon, Native::Semicolon, Native::OpenSquare, Native::CloseSquare,
      Native::OpenParen, Native::CloseParen, Native::OpenBrace, Native::CloseBrace,
      Native::AtKeyword, Native::UnicodeRange,
    };
    result.push_back({kinds[static_cast<size_t>(token.kind)], std::move(text), token.number, std::move(raw)});
  }
  return result;
}

}  // namespace peach::css
