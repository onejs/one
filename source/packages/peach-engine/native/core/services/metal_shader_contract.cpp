#include "wire_contract.h"
#include "metal_entry_selection.h"
#include <cstring>
#include <optional>
namespace peach::services {
namespace {
bool record(const Value& value) { return value.kind == PEACH_SERVICE_OBJECT; }
bool text(const Value& value) { return value.kind == PEACH_SERVICE_TEXT; }
bool presentText(const Value& value) { return text(value) && !value.text.empty(); }
bool finite(const Value& value) { return value.kind == PEACH_SERVICE_NUMBER && std::isfinite(value.number); }
bool hole(const Value& value) { return !value.defined() && value.text == "hole"; }
bool choice(const Value& value, std::initializer_list<const char*> items) { return text(value) && std::any_of(items.begin(), items.end(), [&](auto item) { return value.text == item; }); }
bool library(const Value& value, double limit) {
  if (!record(value)) return false;
  if (choice(value.get("type"), {"source"})) return metalSourceEntries(value.get("sources"));
  const auto& url = value.get("url");
  return choice(value.get("type"), {"compiled"}) && metalLibraryBytes(value.get("metallib"), limit) && (!url.defined() || (record(url) && presentText(url.get("scope")) && presentText(url.get("path")) && presentText(url.get("instance"))));
}
bool offsets(const Value& value) { return value.kind == PEACH_SERVICE_ARRAY && value.items.size() == 2 && std::all_of(value.items.begin(), value.items.end(), [](const Value& item) { return finite(item) && item.number >= 0; }); }
bool argument(const Value& value) {
  if (hole(value)) return true;
  if (!record(value)) return false;
  const auto& kind = value.get("kind");
  if (choice(kind, {"boundingRect"})) return true;
  if (choice(kind, {"float", "float2", "float3", "float4", "floatArray"})) {
    const auto& values = value.get("values");
    const auto width = kind.text == "float" ? 1 : kind.text == "float2" ? 2 : kind.text == "float3" ? 3 : 4;
    return values.kind == PEACH_SERVICE_ARRAY && (kind.text == "floatArray" || values.items.size() == width) && std::all_of(values.items.begin(), values.items.end(), finite);
  }
  if (choice(kind, {"color"})) return value.get("color").defined() && value.get("color").kind != PEACH_SERVICE_NULL;
  if (choice(kind, {"colorArray"})) { const auto& colors = value.get("colors"); return colors.kind == PEACH_SERVICE_ARRAY && std::all_of(colors.items.begin(), colors.items.end(), [](const Value& color) { return hole(color) || (color.defined() && color.kind != PEACH_SERVICE_NULL); }); }
  if (choice(kind, {"data"})) return text(value.get("base64"));
  return choice(kind, {"image"}) && ((presentText(value.get("uri")) && !value.get("systemName").defined()) || (presentText(value.get("systemName")) && !value.get("uri").defined()));
}
bool usage(const Value& value) { return choice(value, {"color", "distortion", "layer", "shape"}); }
bool coverage(const Value& value) { return record(value) && (choice(value.get("type"), {"content"}) || (choice(value.get("type"), {"circle-stroke", "rectangle-stroke"}) && finite(value.get("lineWidth")) && value.get("lineWidth").number >= 0 && value.get("inset").kind == PEACH_SERVICE_BOOLEAN)); }
}
WireResult metalShaderContract(WireContract contract, const Value& arguments) {
  if (contract == WireContract::MetalEntrySelection) {
    const auto& check = arguments.get("argumentCount");
    if (check.defined()) {
      const auto& expectedValue = arguments.get("expected");
      if (arguments.get("usage").text == "shape" &&
          (!finite(check) || !finite(expectedValue) || check.number < expectedValue.number))
        return {record({{"code", 2.0},
            {"message", metalStitchFailure(arguments.get("name").text, check.number, expectedValue.number)}})};
      return {Value::null()};
    }
    const auto& sources = arguments.get("sources").items;
    const auto& name = arguments.get("name").text;
    const auto match = selectMetalEntry(name, sources.size(),
        [&](size_t i) -> std::optional<std::string> {
          const auto& error = sources[i].get("error");
          return error.defined() ? std::optional(error.text) : std::nullopt;
        },
        [&](size_t i, const std::string& symbolName) {
          const auto& symbols = sources[i].get("symbols").items;
          return std::any_of(symbols.begin(), symbols.end(), [&](const auto& symbol) {
            return symbol.text == symbolName;
          });
        });
    return match.code ? WireResult{record({{"code", double(match.code)}, {"message", match.message}})} :
        WireResult{record({{"index", double(match.index)}})};
  }
  if (contract == WireContract::MetalCompilerWorkgroup) {
    const bool valid = arguments.kind == PEACH_SERVICE_ARRAY && arguments.items.size() == 3 &&
        std::all_of(arguments.items.begin(), arguments.items.end(), [](const Value& value) { return hole(value) || (finite(value) && std::floor(value.number) == value.number && value.number > 0 && value.number <= 2147483647.0); });
    return valid ? WireResult{Value::null()} : WireResult{{}, "Metal compute workgroup dimensions must be positive signed 32-bit integers", false, true};
  }
  if (contract == WireContract::MetalCompilerSource) {
    const auto& sourceValue = arguments.get("source");
    const auto& limitValue = arguments.get("limit");
    const auto& sourceLengthValue = arguments.get("sourceLength");
    if (!text(sourceValue) || !finite(limitValue) || limitValue.number < 0 ||
        !finite(sourceLengthValue) || sourceLengthValue.number < 0 ||
        sourceValue.text.size() % sizeof(char16_t) != 0)
      return {{}, "Metal source exceeds 2 MiB or is not valid Unicode"};
    const auto& source = sourceValue.text;
    const auto size = source.size() / sizeof(char16_t);
    const auto limit = limitValue.number;
    const auto unit = [&](size_t index) { char16_t value; std::memcpy(&value, source.data() + index * sizeof(char16_t), sizeof(value)); return value; };
    if (sourceLengthValue.number > limit) return {{}, "Metal source exceeds 2 MiB or contains an embedded NUL"};
    for (size_t i = 0; i < size; ++i) if (!unit(i)) return {{}, "Metal source exceeds 2 MiB or contains an embedded NUL"};
    size_t bytes = 0;
    for (size_t i = 0; i < size; ++i) {
      const auto value = unit(i);
      if (value >= 0xd800 && value <= 0xdbff) {
        if (++i == size || unit(i) < 0xdc00 || unit(i) > 0xdfff) return {{}, "Metal source exceeds 2 MiB or is not valid Unicode"};
        bytes += 4;
      } else if (value >= 0xdc00 && value <= 0xdfff) return {{}, "Metal source exceeds 2 MiB or is not valid Unicode"};
      else bytes += value < 0x80 ? 1 : value < 0x800 ? 2 : 3;
    }
    if (bytes > limit) return {{}, "Metal source exceeds 2 MiB or is not valid Unicode"};
    return {Value::null()};
  }
  const auto& value = arguments;
  const auto limit = kMaxMetalLibraryBytes;
  if (contract == WireContract::MetalShaderLibrary) return {Value(library(value, limit))};
  if (!record(value) || !library(value.get("library"), limit) || !usage(value.get("usage")) || !presentText(value.get("function"))) return {Value(false)};
  if (contract == WireContract::MetalShaderCompileRequest) { const auto& count = value.get("argumentCount"); return {Value(finite(count) && std::floor(count.number) == count.number && count.number >= 0 && count.number <= 9007199254740991.0)}; }
  const auto& args = value.get("arguments");
  return {Value((value.get("usage").text != "shape" || (offsets(value.get("boundsOutset")) && coverage(value.get("coverage")))) && offsets(value.get("maxSampleOffset")) && args.kind == PEACH_SERVICE_ARRAY && std::all_of(args.items.begin(), args.items.end(), argument) && value.get("enabled").kind == PEACH_SERVICE_BOOLEAN)};
}
}
