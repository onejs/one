#ifndef PEACH_CORE_STYLE_CASCADE_VALUE_SUBSTITUTION_H_
#define PEACH_CORE_STYLE_CASCADE_VALUE_SUBSTITUTION_H_

#include "query_condition.h"
#include "property_registrations.h"
#include "rule_set.h"
#include "value_math.h"

#include <functional>
#include <map>
#include <memory>
#include <span>
#include <string>

namespace peach::css {

using SharedValue = std::shared_ptr<const ValueTokens>;
using LookupVariable = std::function<SharedValue(std::string_view)>;
struct VariableRegistration;
using FindVariableRegistration = std::function<const VariableRegistration*(std::string_view)>;

struct ValueDependencies {
  uint32_t bits = 0;
  uint32_t queryInputs = 0;
  std::vector<std::string> variables;
  std::vector<std::pair<std::string, SharedValue>> parentVariables;

  SharedValue readParentVariable(std::string_view, const LookupVariable&);

  void readVariable(std::string_view name);
};

struct ValueFunctions {
  LookupVariable parentVariable;
  std::function<SharedValue(ValueView)> environment;
  std::function<SharedValue(ValueView)> attribute;
  std::function<std::optional<std::string_view>(std::string_view)> attributeText;
};

bool hasValueSubstitution(ValueView value);
bool validSubstitutionSyntax(ValueView value);
bool validCustomValue(ValueView value);
std::optional<ValueTokens> substituteValue(ValueView value, const LookupVariable& lookup,
                                           const ValueFunctions& functions, const QueryEnvironment& environment,
                                           const FindVariableRegistration& registration, ValueDependencies& reads);

struct VariableRegistration {
  bool inherits = true;
  // as computed, like each value the property has
  SharedValue initial;
  // null for a value the syntax does not take, and unset where it takes any
  std::function<SharedValue(SharedValue)> compute;
  // its values hold lengths, which descendants inherit in pixels
  bool measured = false;
  std::optional<RegistrationType> singleType;
};

struct VariableDeclaration {
  ValueView value;
  CascadePosition position;
};
using VariableDeclarations = std::multimap<std::string_view, VariableDeclaration, std::less<>>;

class Variables {
 public:
  using Values = std::map<std::string, SharedValue, std::less<>>;

  std::optional<SharedValue> inheritedValue(std::string_view name) const;
  std::optional<SharedValue> localValue(std::string_view name) const;
  SharedValue get(std::string_view name, const FindVariableRegistration& find) const;

 private:
  friend std::shared_ptr<const Variables> computeVariables(
      const std::shared_ptr<const Variables>&, const VariableDeclarations&,
      const FindVariableRegistration&, const ValueFunctions&, const QueryEnvironment&, ValueDependencies&,
      std::vector<std::string>*);
  friend std::shared_ptr<const Variables> measureVariables(
      const std::shared_ptr<const Variables>&, std::span<const std::string>,
      const FindVariableRegistration&, const LengthContext&, uint32_t&);

  struct Inherited {
    std::shared_ptr<const Inherited> parent;
    Values overrides;
    unsigned depth = 1;
  };

  std::shared_ptr<const Inherited> inherited_;
  Values local_;
};

std::shared_ptr<const Variables> computeVariables(
    const std::shared_ptr<const Variables>& parent, const VariableDeclarations& authored,
    const FindVariableRegistration& find, const ValueFunctions& functions,
    const QueryEnvironment& environment, ValueDependencies& reads,
    std::vector<std::string>* overrides = nullptr);

// `names`, which the variables set, with the units that depend on the element turned into pixels
std::shared_ptr<const Variables> measureVariables(
    const std::shared_ptr<const Variables>& variables, std::span<const std::string> names,
    const FindVariableRegistration& find, const LengthContext& lengths, uint32_t& reads);

}  // namespace peach::css

#endif
