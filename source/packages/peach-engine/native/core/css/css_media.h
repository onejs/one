#pragma once

#ifndef PEACH_NO_CSS_CASCADE
#include "../style/cascade/query_condition.h"

namespace peach_core_impl {

class CssHost;

// what media queries evaluate against, for @media rules and matchMedia alike
peach::css::QueryEnvironment cssQueryEnvironment(const CssHost&);

}
#endif
