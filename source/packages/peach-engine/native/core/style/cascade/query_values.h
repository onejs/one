#pragma once

#include "query_condition.h"
#include "value_substitution.h"

namespace peach::css {

std::optional<bool> evaluateValueQuery(ValueView, const QueryEnvironment&,
                                      const LookupVariable&, const FindVariableRegistration&,
                                      ValueDependencies&);
bool stylePropertySet(const SharedValue&, const VariableRegistration*);

}
