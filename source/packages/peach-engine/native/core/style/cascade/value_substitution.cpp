#include "value_substitution.h"
#include "query_values.h"
#include "value_properties.h"

#include <algorithm>
#include <set>

namespace peach::css {
namespace {

using Kind = ValueTokenKind;
constexpr size_t maxSubstitutedTokens = 65536;

enum class Function { Other, Variable, Environment, Attribute, If };

Function functionFor(const ValueToken& token) {
  if (token.kind != Kind::Function) return Function::Other;
  if (cssEqual(token.text, "var")) return Function::Variable;
  if (cssEqual(token.text, "env")) return Function::Environment;
  if (cssEqual(token.text, "attr")) return Function::Attribute;
  if (cssEqual(token.text, "if")) return Function::If;
  return Function::Other;
}

bool isCustomName(ValueView name) {
  return name.size() == 1 && name.front().kind == Kind::Ident &&
    name.front().text.size() > 2 && name.front().text.starts_with("--");
}

bool keyword(ValueView value, std::string_view name) {
  return value.size() == 1 && value.front().kind == Kind::Ident && cssEqual(value.front().text, name);
}

bool validEnvironmentName(ValueView name) {
  if (name.empty() || name.front().kind != Kind::Ident) return false;
  for (const auto& token : name.subspan(1)) {
    if (token.kind == Kind::Whitespace) continue;
    if (token.kind != Kind::Number || token.number < 0 ||
        token.spelling.find_first_not_of("+0123456789") != std::string::npos) return false;
  }
  return true;
}

class ValueSubstitution {
 public:
  ValueSubstitution(const LookupVariable& lookup, const ValueFunctions& functions,
               const QueryEnvironment& environment, const FindVariableRegistration& registration,
               ValueDependencies& reads)
      : lookup_(lookup), functions_(functions), environment_(environment), registration_(registration), reads_(reads) {}

  std::optional<ValueTokens> resolve(ValueView source, unsigned depth = 0) {
    if (depth > 64 || source.size() > maxSubstitutedTokens) return {};
    ValueTokens result;
    result.reserve(source.size());
    for (size_t i = 0; i < source.size(); ++i) {
      const Function function = functionFor(source[i]);
      if (function == Function::Other) {
        if (result.size() == maxSubstitutedTokens) return {};
        result.push_back(source[i]);
        continue;
      }
      const auto afterOpen = source.subspan(i + 1);
      const size_t close = valueSeparator(afterOpen, Kind::CloseParen);
      if (close == afterOpen.size() || afterOpen[close].kind != Kind::CloseParen) return {};
      const auto arguments = afterOpen.first(close);
      std::optional<ValueTokens> replacement;
      if (function == Function::If) {
        replacement = conditional(arguments, depth);
      } else {
        const size_t comma = valueSeparator(arguments, Kind::Comma);
        const auto name = trimValue(arguments.first(comma));
        SharedValue found;
        switch (function) {
          case Function::Variable:
            if (!isCustomName(name)) return {};
            reads_.readVariable(name.front().text);
            found = lookup_(name.front().text);
            break;
          case Function::Environment:
            if (!validEnvironmentName(name)) return {};
            reads_.bits |= Environment | EnvironmentValue;
            if (functions_.environment) found = functions_.environment(name);
            break;
          case Function::Attribute:
            if (name.empty() || name.front().kind != Kind::Ident) return {};
            reads_.bits |= AttributeValue;
            if (functions_.attribute) found = functions_.attribute(name);
            break;
          default: break;
        }
        if (found) replacement = *found;
        else if (comma < arguments.size())
          replacement = resolve(arguments.subspan(comma + 1), depth + 1);
        else if (function == Function::Attribute && name.size() == 1)
          replacement = ValueTokens{{Kind::String, {}}};
      }
      if (!replacement) return {};
      const auto tokens = trimValue(*replacement);
      const bool joinsLeft = !result.empty() && result.back().kind != Kind::Whitespace;
      const bool joinsRight = i + close + 2 < source.size() &&
                               source[i + close + 2].kind != Kind::Whitespace;
      if (result.size() + tokens.size() + joinsLeft + joinsRight > maxSubstitutedTokens) return {};
      if (joinsLeft) result.push_back({Kind::Whitespace, {}, 0, " "});
      result.insert(result.end(), tokens.begin(), tokens.end());
      if (joinsRight) result.push_back({Kind::Whitespace, {}, 0, " "});
      i += close + 1;
    }
    while (!result.empty() && result.back().kind == Kind::Whitespace) result.pop_back();
    const auto trimmed = trimValue(result);
    if (!trimmed.empty()) result.erase(result.begin(), result.begin() + (trimmed.data() - result.data()));
    return result;
  }

 private:
  std::optional<ValueTokens> conditional(ValueView arguments, unsigned depth) {
    std::optional<ValueView> selected;
    while (!(arguments = trimValue(arguments)).empty()) {
      const size_t semicolon = valueSeparator(arguments, Kind::Semicolon);
      const auto branch = arguments.first(semicolon);
      const size_t colon = valueSeparator(branch, Kind::Colon);
      if (colon == branch.size()) return {};
      const auto test = trimValue(branch.first(colon));
      if (test.empty()) return {};
      if (!selected) {
        auto resolved = resolve(test, depth + 1);
        if (resolved && evaluate(*resolved)) selected = branch.subspan(colon + 1);
      }
      if (semicolon == arguments.size()) break;
      arguments = arguments.subspan(semicolon + 1);
    }
    return selected ? resolve(*selected, depth + 1) : std::optional<ValueTokens>(ValueTokens{});
  }

  bool evaluate(ValueView test) {
    if (keyword(test, "else")) return true;
    LookupVariable read = [this](std::string_view name) {
      reads_.readVariable(name);
      return lookup_(name);
    };
    return evaluateValueQuery(test, environment_, read, registration_, reads_).value_or(false);
  }

  const LookupVariable& lookup_;
  const ValueFunctions& functions_;
  const QueryEnvironment& environment_;
  const FindVariableRegistration& registration_;
  ValueDependencies& reads_;
};

class VariableResolver {
 public:
  VariableResolver(const Variables* parent, const VariableDeclarations& authored,
                   const FindVariableRegistration& find, const ValueFunctions& functions,
                   const QueryEnvironment& environment, ValueDependencies& reads)
      : parent_(parent), authored_(authored), find_(find), functions_(functions),
        environment_(environment), reads_(reads) {}

  SharedValue resolve(std::string_view name) {
    const auto* registration = find_ ? find_(name) : nullptr;
    if (auto done = resolved_.find(name); done != resolved_.end()) return done->second.first;
    const auto [first, end] = authored_.equal_range(name);
    if (first == end) return inherited(name, registration);
    auto cycle = std::find(resolving_.begin(), resolving_.end(), name);
    if (cycle != resolving_.end()) {
      cyclic_.insert(cycle, resolving_.end());
      return {};
    }
    if (resolving_.size() >= 128) return {};
    resolving_.push_back(first->first);
    SharedValue result;
    struct Rollback { CascadePosition position; bool origin; };
    std::vector<Rollback> rollbacks;
    bool found = false;
    for (auto it = end; it != first;) {
      const auto& declaration = (--it)->second;
      if (std::ranges::any_of(rollbacks, [&](const Rollback& rollback) {
        return cascadeReverts(rollback.position, declaration.position, rollback.origin);
      })) continue;
      auto value = trimValue(declaration.value);
      std::optional<ValueTokens> substituted;
      const bool changed = hasValueSubstitution(value);
      if (changed) {
        LookupVariable lookup = [this](std::string_view key) { return resolve(key); };
        substituted = substituteValue(value, lookup, functions_, environment_, find_, reads_);
        value = substituted ? ValueView(*substituted) : ValueView{};
      }
      const bool revert = keyword(value, "revert");
      if (revert || keyword(value, "revert-layer")) {
        rollbacks.push_back({declaration.position, revert});
        continue;
      }
      found = true;
      if (keyword(value, "initial")) {
        if (registration) result = registration->initial;
      } else if (keyword(value, "inherit")) {
        reads_.readVariable(name);
        result = functions_.parentVariable
            ? reads_.readParentVariable(name, functions_.parentVariable)
            : (parent_ ? parent_->get(name, find_) : (registration ? registration->initial : nullptr));
      } else if (keyword(value, "unset")) {
        result = inherited(name, registration);
      } else if (substituted) {
        result = std::make_shared<ValueTokens>(std::move(*substituted));
      } else if (!changed) {
        result = std::make_shared<ValueTokens>(value.begin(), value.end());
      }
      break;
    }
    if (!found) result = inherited(name, registration);
    if (cyclic_.contains(name)) result.reset();
    if (registration && registration->compute) {
      if (result) result = registration->compute(std::move(result));
      if (!result) {
        if (registration->inherits) reads_.readVariable(name);
        result = inherited(name, registration);
      }
    }
    resolving_.pop_back();
    resolved_.emplace(name, std::pair(result, found));
    return result;
  }

  bool overrides(std::string_view name) const { return resolved_.at(name).second; }

 private:
  SharedValue inherited(std::string_view name, const VariableRegistration* registration) const {
    if (!registration || registration->inherits) {
      if (functions_.parentVariable) return reads_.readParentVariable(name, functions_.parentVariable);
      if (parent_)
        if (auto result = parent_->inheritedValue(name)) return *result;
    }
    return registration ? registration->initial : nullptr;
  }

  const Variables* parent_;
  const VariableDeclarations& authored_;
  const FindVariableRegistration& find_;
  const ValueFunctions& functions_;
  const QueryEnvironment& environment_;
  ValueDependencies& reads_;
  std::map<std::string_view, std::pair<SharedValue, bool>, std::less<>> resolved_;
  std::vector<std::string_view> resolving_;
  std::set<std::string_view> cyclic_;
};

}  // namespace

SharedValue ValueDependencies::readParentVariable(std::string_view name, const LookupVariable& lookup) {
  const auto match = std::ranges::lower_bound(parentVariables, name, {}, &std::pair<std::string, SharedValue>::first);
  if (match != parentVariables.end() && match->first == name) return match->second;
  auto value = lookup(name);
  parentVariables.emplace(match, name, value);
  return value;
}

void ValueDependencies::readVariable(std::string_view name) {
  auto position = std::lower_bound(variables.begin(), variables.end(), name);
  if (position == variables.end() || *position != name) variables.emplace(position, name);
}

bool hasValueSubstitution(ValueView value) {
  return std::any_of(value.begin(), value.end(), [](const ValueToken& token) {
    return functionFor(token) != Function::Other;
  });
}

bool validSubstitutionSyntax(ValueView value) {
  for (size_t i = 0; i < value.size(); ++i) {
    const auto function = functionFor(value[i]);
    if (function == Function::Other) continue;
    const auto rest = value.subspan(i + 1);
    const auto close = valueSeparator(rest, Kind::CloseParen);
    if (close == rest.size() || rest[close].kind != Kind::CloseParen) return false;
    const auto arguments = rest.first(close);
    const auto comma = valueSeparator(arguments, Kind::Comma);
    const auto name = trimValue(arguments.first(comma));
    if (function == Function::Variable && (!isCustomName(name) ||
        (comma < arguments.size() && !validCustomValue(arguments.subspan(comma + 1))))) return false;
    if (function == Function::Environment && !validEnvironmentName(name)) return false;
    if (function == Function::Attribute && (name.empty() || name.front().kind != Kind::Ident)) return false;
    if (function == Function::If && valueSeparator(arguments, Kind::Colon) == arguments.size()) return false;
  }
  return true;
}

bool validCustomValue(ValueView value) {
  return valueSeparator(value, Kind::Semicolon) == value.size() &&
         valueSeparator(value, Kind::Delim, "!") == value.size();
}

std::optional<ValueTokens> substituteValue(ValueView value, const LookupVariable& lookup,
                                           const ValueFunctions& functions, const QueryEnvironment& environment,
                                           const FindVariableRegistration& registration, ValueDependencies& reads) {
  return ValueSubstitution(lookup, functions, environment, registration, reads).resolve(value);
}

std::optional<SharedValue> Variables::inheritedValue(std::string_view name) const {
  for (auto group = inherited_.get(); group; group = group->parent.get()) {
    const auto value = group->overrides.find(name);
    if (value != group->overrides.end()) return value->second;
  }
  return {};
}

std::optional<SharedValue> Variables::localValue(std::string_view name) const {
  const auto value = local_.find(name);
  return value == local_.end() ? std::nullopt : std::optional<SharedValue>(value->second);
}

SharedValue Variables::get(std::string_view name, const FindVariableRegistration& find) const {
  if (auto result = localValue(name)) return *result;
  const auto* registration = find ? find(name) : nullptr;
  if (!registration || registration->inherits)
    if (auto result = inheritedValue(name)) return *result;
  return registration ? registration->initial : nullptr;
}

std::shared_ptr<const Variables> computeVariables(
    const std::shared_ptr<const Variables>& parent, const VariableDeclarations& authored,
    const FindVariableRegistration& find, const ValueFunctions& functions,
    const QueryEnvironment& environment, ValueDependencies& reads,
    std::vector<std::string>* names) {
  if (authored.empty() && parent && parent->local_.empty()) return parent;
  auto result = std::make_shared<Variables>();
  if (parent) result->inherited_ = parent->inherited_;
  VariableResolver resolver(parent.get(), authored, find, functions, environment, reads);
  Variables::Values overrides;
  for (auto it = authored.begin(); it != authored.end();) {
    const auto name = it->first;
    it = authored.upper_bound(name);
    auto value = resolver.resolve(name);
    if (!resolver.overrides(name)) continue;
    if (names) names->emplace_back(name);
    const auto* registration = find ? find(name) : nullptr;
    if (registration && !registration->inherits) result->local_.emplace(name, std::move(value));
    else overrides.emplace(name, std::move(value));
  }
  if (!overrides.empty()) {
    auto inherited = result->inherited_;
    unsigned depth = inherited ? inherited->depth + 1 : 1;
    if (depth > 8) {
      for (auto group = inherited.get(); group; group = group->parent.get())
        overrides.insert(group->overrides.begin(), group->overrides.end());
      inherited.reset();
      depth = 1;
    }
    result->inherited_ = std::make_shared<Variables::Inherited>(
      Variables::Inherited{std::move(inherited), std::move(overrides), depth});
  }
  return result;
}

std::shared_ptr<const Variables> measureVariables(
    const std::shared_ptr<const Variables>& variables, std::span<const std::string> names,
    const FindVariableRegistration& find, const LengthContext& lengths, uint32_t& reads) {
  constexpr std::string_view units[]{
    "em", "ex", "ch", "lh", "cqw", "cqh", "cqi", "cqb", "cqmin", "cqmax",
  };
  std::shared_ptr<Variables> result;
  std::shared_ptr<Variables::Inherited> inherited;
  for (const auto& name : names) {
    const auto* registration = find(name);
    if (!registration || !registration->measured) continue;
    const auto& values = registration->inherits ? variables->inherited_->overrides : variables->local_;
    const auto found = values.find(name);
    if (found == values.end() || !found->second) continue;
    std::shared_ptr<ValueTokens> measured;
    for (size_t at = 0; at < found->second->size(); ++at) {
      const auto& token = (*found->second)[at];
      if (token.kind != ValueTokenKind::Dimension ||
          std::ranges::none_of(units, [&](auto unit) { return cssEqual(token.text, unit); })) continue;
      const auto math = parseMath(ValueView(&token, 1));
      const auto length = math ? evaluateMath(*math, lengths, reads) : std::nullopt;
      if (!length || length->kind != QuantityKind::Point) continue;
      if (!measured) measured = std::make_shared<ValueTokens>(*found->second);
      (*measured)[at] = {ValueTokenKind::Dimension, "px", length->value, cssNumber(length->value) + "px"};
    }
    if (!measured) continue;
    if (!result) result = std::make_shared<Variables>(*variables);
    if (!registration->inherits) result->local_.insert_or_assign(name, std::move(measured));
    else {
      if (!inherited) result->inherited_ = inherited = std::make_shared<Variables::Inherited>(*variables->inherited_);
      inherited->overrides.insert_or_assign(name, std::move(measured));
    }
  }
  return result ? result : variables;
}

}  // namespace peach::css
