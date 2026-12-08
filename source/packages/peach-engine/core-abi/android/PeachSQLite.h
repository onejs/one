#pragma once

#include <array>
#include <string>

namespace facebook::jsi {
class Runtime;
}

namespace peach {
void installAndroidSQLite(facebook::jsi::Runtime& runtime, std::array<std::string, 3> paths);
}
