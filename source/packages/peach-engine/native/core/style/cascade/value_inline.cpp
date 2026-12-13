#include "value_inline.h"

#include "value_properties.h"
#include "value_substitution.h"

#include <algorithm>
#include <bit>
#include <cmath>

namespace peach::css {

static size_t inlineHash(std::span<const InlineDeclaration> declarations) {
  size_t hash = declarations.size();
  const auto mix = [&hash](size_t value) {
    hash ^= value + size_t(0x9e3779b97f4a7c15ull) + (hash << 6) + (hash >> 2);
  };
  const std::hash<std::string_view> textHash;
  for (const auto& declaration : declarations) {
    mix(textHash(declaration.name));
    mix((declaration.value.index() << 1) | declaration.important);
    if (const auto* text = std::get_if<std::string_view>(&declaration.value))
      mix(textHash(*text));
    else
      mix(std::hash<uint64_t>{}(std::bit_cast<uint64_t>(std::get<double>(declaration.value))));
  }
  return hash;
}

std::shared_ptr<InlineStyle> InlineStyleCache::find(std::span<const InlineDeclaration> declarations) {
  const auto [first, last] = styles_.equal_range(inlineHash(declarations));
  for (auto it = first; it != last;) {
    auto style = it->second.lock();
    if (!style) {
      it = styles_.erase(it);
      continue;
    }
    if (std::ranges::equal(declarations, style->input,
        [](const InlineDeclaration& a, const InlineStyle::Input& b) {
          if (a.name != b.name || a.important != b.important || a.value.index() != b.value.index())
            return false;
          if (const auto* text = std::get_if<std::string_view>(&a.value))
            return *text == std::get<std::string>(b.value);
          return std::bit_cast<uint64_t>(std::get<double>(a.value)) == std::get<uint64_t>(b.value);
        })) return style;
    ++it;
  }
  return {};
}

void InlineStyleCache::insert(std::span<const InlineDeclaration> declarations,
                              const std::shared_ptr<InlineStyle>& style) {
  size_t bytes = 0;
  style->input.reserve(declarations.size());
  for (const auto& declaration : declarations) {
    const auto* text = std::get_if<std::string_view>(&declaration.value);
    bytes += declaration.name.size() + (text ? text->size() : sizeof(double));
    using Value = decltype(InlineStyle::Input::value);
    style->input.push_back({std::string(declaration.name),
      text ? Value(std::string(*text)) : Value(std::bit_cast<uint64_t>(std::get<double>(declaration.value))),
      declaration.important});
  }
  style->base.reset();
  style->interned = true;
  recent_[cursor_++ % recent_.size()] = declarations.size() <= 16 && bytes <= 256 ? style : nullptr;
  if (cursor_ % 256 == 0)
    std::erase_if(styles_, [](const auto& entry) { return entry.second.expired(); });
  styles_.emplace(inlineHash(declarations), style);
}

bool rollbackKeyword(ValueView value) {
  value = trimValue(value);
  if (value.size() != 1 || value.front().kind != ValueTokenKind::Ident) return false;
  const auto& name = value.front().text;
  return cssEqual(name, "revert-layer") || cssEqual(name, "revert");
}

bool updateInlineStyle(std::span<const InlineDeclaration> declarations, InlineStyle& style,
                       ValueTokens& scratch, uint32_t retained) {
  auto& authored = style.declarations;
  const size_t previousSize = authored.size();
  size_t count = retained ? std::ranges::lower_bound(authored, retained, {}, &AuthoredValue::sourceIndex)
      - authored.begin() : 0;
  authored.reserve(count + declarations.size());
  size_t firstChange = previousSize;
  for (size_t index = 0; index < declarations.size(); ++index) {
    const auto& declaration = declarations[index];
    const auto sourceIndex = retained + static_cast<uint32_t>(index);
    auto name = propertyName(declaration.name);
    if (name.empty()) continue;
    const auto* numeric = std::get_if<double>(&declaration.value);
    auto* prior = count < previousSize ? &authored[count] : nullptr;
    const bool sameProperty = prior && prior->name == name && prior->inlineNumber == bool(numeric) &&
        prior->important == declaration.important;
    if (numeric) {
      if (!std::isfinite(*numeric)) continue;
      if (sameProperty && std::bit_cast<uint64_t>(*numeric) == std::bit_cast<uint64_t>(prior->tokens.front().number)) {
        prior->sourceIndex = sourceIndex;
        ++count;
        continue;
      }
      scratch.clear();
      scratch.push_back({ValueTokenKind::Number, {}, *numeric, cssNumber(*numeric)});
    } else {
      const auto source = std::get<std::string_view>(declaration.value);
      if (sameProperty && prior->tokens.size() == 1 && source == prior->tokens.front().spelling) {
        prior->sourceIndex = sourceIndex;
        ++count;
        continue;
      }
      if (sameProperty && (name == "transform" || name == "opacity" ||
                           name == "background-color" || name == "color")) {
        const auto result = retokenizeNumericValue(source, prior->tokens);
        if (result != NumericRetokenize::Other) {
          if (result == NumericRetokenize::Changed) firstChange = std::min(firstChange, count);
          prior->sourceIndex = sourceIndex;
          ++count;
          continue;
        }
      }
      if (!tokenizeValue(source, scratch) || (scratch.empty() && !name.starts_with("--"))) continue;
      if (hasValueSubstitution(scratch) && !validSubstitutionSyntax(scratch)) continue;
    }
    auto& value = prior ? *prior : authored.emplace_back();
    if (!sameProperty || scratch != value.tokens) {
      firstChange = std::min(firstChange, count);
      value.name = std::move(name);
      value.inlineNumber = numeric != nullptr;
      value.important = declaration.important;
      value.tokens.swap(scratch);
    }
    value.sourceIndex = sourceIndex;
    ++count;
  }
  if (firstChange == previousSize && count == previousSize) return false;
  style.inlineSummaryCount = SIZE_MAX;
  authored.resize(count);
  style.hasImportant = style.hasRollback = style.hasCustom = false;
  for (const auto& declaration : authored) {
    style.hasImportant |= declaration.important;
    style.hasRollback |= !declaration.inlineNumber && rollbackKeyword(declaration.tokens);
    style.hasCustom |= declaration.name.starts_with("--");
  }
  size_t suffix = count;
  while (suffix) {
    const auto& name = authored[suffix - 1].name;
    if (name != "transform" && name != "opacity" && name != "background-color" && name != "color") break;
    --suffix;
  }
  const size_t shared = std::min(firstChange, count);
  if (style.suffixStart < previousSize && style.suffixStart >= suffix &&
      style.suffixStart <= shared && style.suffixStart < count) return true;
  style.base.reset();
  style.suffixStart = shared < count && shared >= suffix ? shared : suffix;
  return true;
}

}  // namespace peach::css
