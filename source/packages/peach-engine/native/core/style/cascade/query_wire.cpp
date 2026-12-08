#include "query_wire.h"

#include <bit>
#include <utility>

namespace peach::css {
namespace {

uint32_t readU32(const uint8_t* bytes) {
  return uint32_t(bytes[0]) | (uint32_t(bytes[1]) << 8) |
    (uint32_t(bytes[2]) << 16) | (uint32_t(bytes[3]) << 24);
}

}

std::optional<std::vector<RuleQuery>> decodeCSSQueries(
  std::span<const uint8_t> bytes, std::span<const uint32_t> atoms) {
  if (bytes.size() < 4) return std::nullopt;
  const auto count = readU32(bytes.data());
  bytes = bytes.subspan(4);
  if (count > bytes.size() / 32) return std::nullopt;
  std::vector<RuleQuery> queries;
  queries.reserve(count);
  for (uint32_t i = 0; i < count; ++i) {
    if (bytes.size() < 16) return std::nullopt;
    const auto* header = bytes.data();
    const auto domainId = readU32(header);
    const auto parent = readU32(header + 4);
    const auto name = readU32(header + 8);
    const auto length = readU32(header + 12);
    bytes = bytes.subspan(16);
    if (domainId > uint32_t(QueryDomain::Container) || parent > i ||
        (name && name >= atoms.size()) || length == 0 || length > bytes.size() / 16)
      return std::nullopt;
    const auto domain = static_cast<QueryDomain>(domainId);
    if ((domain == QueryDomain::Media && name) ||
        (parent && queries[parent - 1].program.domain != domain)) return std::nullopt;
    std::vector<QueryInstruction> code;
    code.reserve(length);
    for (uint32_t j = 0; j < length; ++j) {
      const auto* entry = bytes.data();
      bytes = bytes.subspan(16);
      const auto feature = static_cast<QueryFeature>(entry[0]);
      const auto comparison = static_cast<QueryComparison>(entry[1]);
      const auto unit = static_cast<QueryUnit>(entry[2]);
      const auto localAtom = readU32(entry + 4);
      auto value = std::bit_cast<double>(readU32(entry + 8) | (uint64_t(readU32(entry + 12)) << 32));
      uint32_t atom = 0;
      if (entry[3]) return std::nullopt;
      if (feature == QueryFeature::Style) {
        if (!localAtom || localAtom >= atoms.size()) return std::nullopt;
        atom = atoms[localAtom];
        if (comparison != QueryComparison::Boolean) {
          if (!(value >= 1 && value < atoms.size())) return std::nullopt;
          const auto expected = static_cast<uint32_t>(value);
          if (expected != value) return std::nullopt;
          value = atoms[expected];
        }
      } else if (localAtom) {
        return std::nullopt;
      }
      code.push_back({feature, comparison, unit, atom, value});
    }
    auto program = makeQueryProgram(domain, std::move(code));
    if (!program) return std::nullopt;
    queries.push_back({parent, name ? atoms[name] : 0, std::move(*program)});
  }
  if (!bytes.empty()) return std::nullopt;
  return queries;
}

}
