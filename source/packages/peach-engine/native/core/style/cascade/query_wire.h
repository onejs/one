#pragma once

#include "query_condition.h"

namespace peach::css {

struct RuleQuery {
  uint32_t parent;
  uint32_t name;
  QueryProgram program;
};

std::optional<std::vector<RuleQuery>> decodeCSSQueries(
  std::span<const uint8_t> bytes, std::span<const uint32_t> atoms);

}
