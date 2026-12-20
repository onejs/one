#include "wire_contract.h"
#include <cmath>
#include <cstring>
namespace peach::services {
bool metalSourceEntries(const Value& value) {
  if (value.kind != PEACH_SERVICE_OBJECT) return false;
  const auto& entries = value.get("entries");
  if (entries.kind != PEACH_SERVICE_ARRAY) return false;
  for (const auto& entry : entries.items) {
    if (entry.kind != PEACH_SERVICE_OBJECT || entry.get("path").kind != PEACH_SERVICE_TEXT) return false;
    const auto& path = entry.get("path").text;
    if (path.size() % sizeof(char16_t) != 0) return false;
    const auto& source = entry.get("source");
    const size_t size = path.size()/sizeof(char16_t);
    const auto unit = [&](size_t index) { char16_t value; std::memcpy(&value,path.data()+index*sizeof(value),sizeof(value)); return value; };
    if (size > 4096 || size < 6 || unit(0) == '/') return false;
    constexpr char16_t suffix[] = u".metal";
    for (size_t i=0;i<6;++i) if (unit(size-6+i) != suffix[i]) return false;
    size_t start = 0;
    for (size_t i=0;i<=size;++i) {
      if (i < size && (unit(i) == '\\' || !unit(i))) return false;
      if (i != size && unit(i) != '/') continue;
      const size_t length = i-start;
      if (!length || (unit(start) == '.' && (length == 1 || (length == 2 && unit(start+1) == '.')))) return false;
      start = i+1;
    }
    const auto& hash = source.get("sha256");
    if (source.kind != PEACH_SERVICE_OBJECT || source.get("url").kind != PEACH_SERVICE_TEXT ||
        hash.kind != PEACH_SERVICE_TEXT || hash.text.size() != 64 ||
        !std::all_of(hash.text.begin(),hash.text.end(),[](unsigned char c) { return (c >= 'a' && c <= 'f') || (c >= '0' && c <= '9'); })) return false;
  }
  return true;
}
WireResult metalSourcePack(WireContract contract, const Value& value) {
  const auto fail = [](std::string suffix) { return WireResult{Value(std::move(suffix)),nullptr,true}; };
  if (contract == WireContract::MetalSourceMetadata) {
    const auto& sources = value.get("sources");
    const double limit = value.get("limit").number;
    if (!metalSourceEntries(sources) || !std::isfinite(limit) || limit < 0 ||
        sources.get("entries").items.size() > limit)
      return {{},"Metal source metadata is malformed or exceeds its file cap"};
    return {Value::null()};
  }
  if (contract == WireContract::MetalSourceResponse) {
    if (!value.get("ok").truthy()) {
      const double status = value.get("status").number;
      return fail(" fetch failed: " + std::to_string(std::isfinite(status) ? static_cast<int>(status) : 0));
    }
    const double length = value.get("length").number;
    const double limit = value.get("limit").number;
    if (!value.get("hasBody").truthy() || !std::isfinite(length) || length < 0 || !std::isfinite(limit) || length > limit)
      return fail(" exceeds 2 MiB or has no body");
    return {Value::null()};
  }
  const auto& bytes = value.get("digest").text;
  std::string hash(bytes.size()*2,'0');
  constexpr char digits[] = "0123456789abcdef";
  for (size_t i=0;i<bytes.size();++i) {
    const auto byte = static_cast<unsigned char>(bytes[i]);
    hash[i*2] = digits[byte >> 4]; hash[i*2+1] = digits[byte & 15];
  }
  if (hash != value.get("sha256").text) return fail(" SHA-256 mismatch");
  return {Value::null()};
}
}
