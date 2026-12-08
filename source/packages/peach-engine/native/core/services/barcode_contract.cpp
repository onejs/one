#include "wire_contract.h"
#include "barcode_formats.h"

namespace peach::services {
WireResult barcodeContract(WireContract contract, const Value& value) {
  if (contract == WireContract::BarcodeFormats) {
    auto formats = Value::array();
    for (const auto name : kBarcodeFormats) formats.items.emplace_back(name);
    return {std::move(formats)};
  }
  if (contract == WireContract::BarcodeMask) {
    uint32_t mask = 0;
    for (size_t i = 0; i < value.items.size(); ++i) {
      const auto& format = value.items[i];
      if (!format.defined() && format.text == "hole") continue;
      const auto found = std::find_if(std::begin(kBarcodeFormats), std::end(kBarcodeFormats), [&](const char* name) { return format.kind == PEACH_SERVICE_TEXT && format.text == name; });
      if (found == std::end(kBarcodeFormats)) return {Value(double(i)), nullptr, true};
      mask |= 1u << (found - std::begin(kBarcodeFormats));
    }
    return {Value(double(mask))};
  }
  const auto& bytes = value.text;
  uint64_t offset = 0;
  bool truncated = false;
  auto word = [&]() -> uint32_t {
    if (offset > bytes.size() || bytes.size() - offset < 4) { truncated = true; return 0; }
    const auto* source = reinterpret_cast<const uint8_t*>(bytes.data()) + offset;
    offset += 4;
    return uint32_t(source[0]) | (uint32_t(source[1]) << 8) | (uint32_t(source[2]) << 16) | (uint32_t(source[3]) << 24);
  };
  auto fail = []() -> WireResult { return {{}, "Offset is outside the bounds of the DataView", false, true}; };
  const auto count = word();
  auto barcodes = Value::array();
  for (uint32_t i = 0; i < count && !truncated; ++i) {
    const auto format = word(), length = word();
    if (truncated) return fail();
    if (format >= std::size(kBarcodeFormats)) return {{}, "barcode reader returned an invalid format"};
    auto corners = Value::array();
    double minX = 2147483647.0, minY = minX, maxX = -2147483648.0, maxY = maxX;
    for (unsigned corner = 0; corner < 4; ++corner) {
      const double x = int32_t(word()), y = int32_t(word());
      minX = std::min(minX, x); minY = std::min(minY, y);
      maxX = std::max(maxX, x); maxY = std::max(maxY, y);
      corners.items.push_back(record({{"x", x}, {"y", y}}));
    }
    if (truncated) return fail();
    const auto start = std::min<uint64_t>(offset, bytes.size());
    const auto end = std::min<uint64_t>(offset + length, bytes.size());
    barcodes.items.push_back(record({{"format", kBarcodeFormats[format]}, {"textOffset", double(start)}, {"textLength", double(end - start)}, {"cornerPoints", std::move(corners)}, {"boundingBox", record({{"x", minX}, {"y", minY}, {"width", maxX - minX}, {"height", maxY - minY}})}}));
    offset += length;
  }
  if (truncated) return fail();
  return {std::move(barcodes)};
}
}
