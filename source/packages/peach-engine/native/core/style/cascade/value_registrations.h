#ifndef PEACH_CORE_STYLE_CASCADE_VALUE_REGISTRATIONS_H_
#define PEACH_CORE_STYLE_CASCADE_VALUE_REGISTRATIONS_H_

#include "property_registrations.h"
#include "value_substitution.h"

namespace peach::css {

VariableRegistration valueRegistration(const PropertyRegistration&, SharedValue initial);

}  // namespace peach::css

#endif
