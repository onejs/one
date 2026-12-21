#include "provider_policy.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <unordered_map>

namespace peach::services {
Value nativeUIProviderPolicy(const Value& command) {
  if (command.get("kind").text == "user-agent") {
    auto token = [](const Value& bytes) {
      std::string result;
      for (const auto& item : bytes.items) {
        const double raw = std::isfinite(item.number) ? std::clamp(item.number, 0.0, 255.0) : 0.0;
        const auto byte = static_cast<unsigned char>(raw);
        if ((byte >= 'A' && byte <= 'Z') || (byte >= 'a' && byte <= 'z') ||
            (byte >= '0' && byte <= '9') || (byte && std::strchr("!$&'*+-._~", byte)))
          result.push_back(byte);
        else { result.push_back('%'); result.push_back("0123456789ABCDEF"[byte >> 4]); result.push_back("0123456789ABCDEF"[byte & 15]); }
      }
      return result;
    };
    const auto version = token(command.get("version"));
    return token(command.get("name")) + (version.empty() ? " (unknown version)" : "/" + version) +
           " CFNetwork/3896.100.1.2.1 Darwin/27.0.0";
  }
  const auto& query = command.get("query");
  const auto& permission = command.get("permission");
  const auto& entries = command.get("entries").items;
  std::unordered_map<std::string, double> allowed;
  for (const auto& id : permission.get("limitedResourceIds").items) allowed[id.text] = 1;
  const auto status = permission.get("status").text;
  const auto assetType = query.get("assetType").defined() ? query.get("assetType").text : "All";
  std::vector<size_t> readable;
  size_t start = 0;
  bool cursorFound = false;
  for (size_t index = 0; index < entries.size(); ++index) {
    const auto& entry = entries[index];
    if (status != "authorized" && (status != "limited" || !allowed.count(entry.get("id").text))) continue;
    if (assetType != "All" && entry.get("mediaType").text != (assetType == "Videos" ? "video" : "photo")) continue;
    readable.push_back(index);
    if (!cursorFound && query.get("after").truthy() && entry.get("id").text == query.get("after").text) {
      start = readable.size();
      cursorFound = true;
    }
  }
  const double rawFirst = query.get("first").number;
  const double first = std::isfinite(rawFirst) ? std::max(0.0, rawFirst) : 0.0;
  const double end = static_cast<double>(start) + first;
  const size_t stop = std::isnan(end) ? 0 : end >= readable.size() ? readable.size() : static_cast<size_t>(end);
  auto indices = Value::array();
  for (size_t index = start; index < stop; ++index) indices.items.emplace_back(static_cast<double>(readable[index]));
  auto cursor = indices.items.empty() ? Value::null() : entries[readable[stop - 1]].get("id");
  const bool hasNextPage = start + indices.items.size() < readable.size();
  return record({{"indices", std::move(indices)}, {"endCursor", std::move(cursor)},
                 {"hasNextPage", hasNextPage}, {"totalCount", static_cast<double>(readable.size())}});
}
}
