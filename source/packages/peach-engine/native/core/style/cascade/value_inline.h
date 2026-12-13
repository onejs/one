#ifndef PEACH_CORE_STYLE_CASCADE_VALUE_INLINE_H_
#define PEACH_CORE_STYLE_CASCADE_VALUE_INLINE_H_

#include "value_tokens.h"

#include <array>
#include <cstdint>
#include <memory>
#include <unordered_map>
#include <variant>

namespace peach::css {

struct InlineDeclaration {
  std::string_view name;
  std::variant<std::string_view, double> value;
  bool important = false;
};

struct AuthoredValue {
  std::string name;
  ValueTokens tokens;
  bool inlineNumber = false;
  // retention counts source declarations, including those dropped during tokenization.
  uint32_t sourceIndex = 0;
  bool important = false;

  bool operator==(const AuthoredValue&) const = default;
};

struct InlineStyleBase;

struct InlineStyle {
  struct Input {
    std::string name;
    std::variant<std::string, uint64_t> value;
    bool important;
  };
  size_t suffixStart = 0;
  bool hasImportant = false;
  bool hasRollback = false;
  bool hasCustom = false;
  bool interned = false;
  std::vector<AuthoredValue> declarations;
  std::vector<Input> input;
  mutable std::shared_ptr<const InlineStyleBase> base;
  mutable size_t inlineSummaryCount = SIZE_MAX;
  mutable size_t inlineBytes = 0;
  mutable uint64_t inlineHash = 0;
};

class InlineStyleCache {
public:
  std::shared_ptr<InlineStyle> find(std::span<const InlineDeclaration>);
  void insert(std::span<const InlineDeclaration>, const std::shared_ptr<InlineStyle>&);
private:
  // keep common declarations interned across a gap between unmount and replacement.
  std::array<std::shared_ptr<InlineStyle>, 128> recent_;
  size_t cursor_ = 0;
  std::unordered_multimap<size_t, std::weak_ptr<InlineStyle>> styles_;
};

bool rollbackKeyword(ValueView);
bool updateInlineStyle(std::span<const InlineDeclaration>, InlineStyle&, ValueTokens& scratch,
                       uint32_t retained = 0);

}  // namespace peach::css

#endif
