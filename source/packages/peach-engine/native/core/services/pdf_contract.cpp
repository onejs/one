#include "embed_contract.h"

namespace peach::services {
namespace {
bool object(const Value& value) { return value.kind == PEACH_SERVICE_OBJECT || value.kind == PEACH_SERVICE_ARRAY; }
bool positive(const Value& value) { return value.kind == PEACH_SERVICE_NUMBER && std::isfinite(value.number) && value.number > 0; }
bool identifier(const Value& value) { return positive(value) && std::floor(value.number) == value.number && value.number <= 9007199254740991.0; }
}
bool pdfPageRequest(const Value& value) {
  if (!object(value)) return false;
  const auto& page = value.get("page");
  const auto& width = value.get("width");
  if (!(identifier(page) || (page.kind == PEACH_SERVICE_NUMBER && page.number == 0)) ||
      width.kind != PEACH_SERVICE_NUMBER || width.number < 0 || width.number > 4096 ||
      std::floor(width.number) != width.number) return false;
  const auto& type = value.get("type");
  if (type.kind != PEACH_SERVICE_TEXT) return false;
  if (type.text == "coreGraphics") return page.number > 0 || width.number == 0;
  if (type.text != "pdfKit" || page.number == 0 || width.number == 0) return false;
  const auto& rotation = value.get("rotation");
  if (rotation.kind != PEACH_SERVICE_NUMBER ||
      (rotation.number != 0 && rotation.number != 90 && rotation.number != 180 && rotation.number != 270)) return false;
  const auto& crop = value.get("crop");
  if (crop.kind != PEACH_SERVICE_ARRAY || crop.items.size() != 4 ||
      !std::all_of(crop.items.begin(), crop.items.end(), [](const Value& point) {
        return point.kind == PEACH_SERVICE_NUMBER && std::isfinite(point.number);
      })) return false;
  return crop.items[2].number > crop.items[0].number && crop.items[3].number > crop.items[1].number;
}
bool pdfContract(const Value& value, bool response, unsigned pageCount) {
  if (!object(value) || value.get("type").kind != PEACH_SERVICE_TEXT) return false;
  const auto& type = value.get("type").text;
  if (!response) {
    if (type == "close") return true;
    if (type == "cancel") return identifier(value.get("id"));
    return type == "render" && identifier(value.get("id")) && identifier(value.get("page")) && identifier(value.get("width"));
  }
  if (type == "ready") {
    const auto& pages = value.get("pages");
    return pages.kind == PEACH_SERVICE_ARRAY && pageCount > 0 && std::all_of(pages.items.begin(), pages.items.end(), [](const Value& page) {
      return object(page) && positive(page.get("width")) && positive(page.get("height"));
    });
  }
  if (type == "page") return identifier(value.get("id")) && value.get("bytes").kind == PEACH_SERVICE_RESOURCE && value.get("bytes").text == "ArrayBuffer";
  return type == "error" && (value.get("id").kind == PEACH_SERVICE_NULL || identifier(value.get("id"))) && value.get("message").kind == PEACH_SERVICE_TEXT;
}
}
