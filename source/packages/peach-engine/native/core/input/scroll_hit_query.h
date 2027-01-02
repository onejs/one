#pragma once

#include "scroll_drag.h"

namespace peach::input {
struct ScrollHitQuery {
  int hit;
  double x, y;
  bool scene_tags = false;
};

// answers a count and either view tags on the hit path or bound scene slots
std::vector<double> query_scroll_hits(const std::vector<scroll::MirrorRecords::Hit>& mirrors,
                                      const ScrollHitQuery& query, bool bindings);
}
