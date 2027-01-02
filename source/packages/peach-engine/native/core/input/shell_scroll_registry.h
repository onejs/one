#pragma once

#include <string_view>
#include <vector>

namespace peach::scroll {

// appends one MirrorRecords op 50 row per imported scroll view on `surface`
// that moves through a worklet slot block, from its scroll config, presented
// geometry and hit facts; returns the surface's imported generation, 0 for none
double imported_scroll_rows(std::string_view surface, std::vector<double>& rows, bool preview = false);

}  // namespace peach::scroll
