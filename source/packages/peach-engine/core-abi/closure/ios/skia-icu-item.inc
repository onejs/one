#include <cstdlib>
#include <cstring>
#include <mutex>
#include <unordered_map>
#include <zlib.h>

static const DataHeader* unpackSkiaICUItem(
    const DataHeader* header, int32_t& length, UErrorCode& error) {
  const auto* source = reinterpret_cast<const uint8_t*>(header);
  if (length < 8 || std::memcmp(source, "pICU", 4) != 0) return header;

  static std::mutex lock;
  // icu can retain pointers into its common data for the rest of the process.
  [[clang::no_destroy]] static std::unordered_map<const DataHeader*, DataHeader*> items;
  std::lock_guard<std::mutex> guard(lock);
  uint32_t rawSize;
  std::memcpy(&rawSize, source + 4, sizeof(rawSize));
  if (const auto item = items.find(header); item != items.end()) {
    length = rawSize;
    return item->second;
  }
  auto* data = static_cast<DataHeader*>(std::malloc(rawSize));
  if (!data) {
    error = U_MEMORY_ALLOCATION_ERROR;
    return nullptr;
  }
  uLongf decoded = rawSize;
  if (uncompress(reinterpret_cast<Bytef*>(data), &decoded, source + 8, length - 8) != Z_OK ||
      decoded != rawSize) {
    std::free(data);
    error = U_INVALID_FORMAT_ERROR;
    return nullptr;
  }
  items.emplace(header, data);
  length = rawSize;
  return data;
}
