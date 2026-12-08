#include "pasteboard_url.h"
#include <string_view>
namespace peach::services {
namespace {
bool alpha(unsigned char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z'); }
bool digit(unsigned char c) { return c >= '0' && c <= '9'; }
bool hex(unsigned char c) { return digit(c) || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F'); }
bool base(unsigned char c) { return alpha(c) || digit(c) || std::string_view("-._~!$&'()*+,;=").find(c) != std::string_view::npos; }
bool characters(std::string_view text, std::string_view extra) { for (unsigned char c : text) if (!base(c) && extra.find(c) == std::string_view::npos) return false; return true; }
bool host(std::string_view text, bool addressbook) {
  std::string_view rest;
  if (!text.empty() && text.front() == '[') {
    const auto close = text.find(']'); if (close == text.npos) return false;
    const auto host = text.substr(1, close - 1);
    const auto zone = host.find('%');
    if (zone == host.npos) { if (!characters(host, ":")) return false; }
    else if (!characters(host.substr(0, zone), ":") || host.substr(zone, 3) != "%25" || !characters(host.substr(zone + 3), "%")) return false;
    rest = text.substr(close + 1);
  } else {
    const auto colon = text.find(':');
    if (!characters(text.substr(0, colon), "%")) return false;
    rest = colon == text.npos ? std::string_view() : text.substr(colon);
  }
  if (rest.empty()) return true;
  if (rest.front() != ':') return false;
  rest.remove_prefix(1);
  if (addressbook) return rest.find_first_of("\r\n") == rest.npos && rest.find("\xe2\x80\xa8") == rest.npos && rest.find("\xe2\x80\xa9") == rest.npos;
  for (unsigned char c : rest) if (!digit(c)) return false;
  return true;
}
bool authority(std::string_view text, bool addressbook) {
  const auto at = text.find('@');
  if (at != text.npos && characters(text.substr(0, at), ":%") && host(text.substr(at + 1), addressbook)) return true;
  return host(text, addressbook);
}
}
std::optional<std::string> pasteboardURL(const std::string& input) {
  const std::string_view value(input);
  if (value.empty() || !alpha(value.front())) return {};
  const auto colon = value.find(':'); if (colon == value.npos) return {};
  for (size_t i = 1; i < colon; ++i) if (!alpha(value[i]) && !digit(value[i]) && std::string_view("+.-").find(value[i]) == value.npos) return {};
  for (size_t i = 0; i < value.size(); ++i) if (value[i] == '%' && (i + 2 >= value.size() || !hex(value[i + 1]) || !hex(value[i + 2]))) return {};
  auto remaining = value.substr(colon + 1);
  if (remaining.substr(0, 2) == "//") {
    remaining.remove_prefix(2);
    const auto end = remaining.find_first_of("/?#");
    if (!authority(remaining.substr(0, end), value.substr(0, colon) == "addressbook")) return {};
    remaining = end == value.npos ? std::string_view() : remaining.substr(end);
  }
  const auto path = remaining.find_first_of("?#");
  if (!characters(remaining.substr(0, path), ":@%/")) return {};
  remaining = path == value.npos ? std::string_view() : remaining.substr(path);
  if (!remaining.empty() && remaining.front() == '?') {
    remaining.remove_prefix(1); const auto end = remaining.find('#');
    if (!characters(remaining.substr(0, end), ":@%/?")) return {};
    remaining = end == value.npos ? std::string_view() : remaining.substr(end);
  }
  if (!remaining.empty() && !characters(remaining.substr(1), ":@%/?")) return {};
  return input;
}
}
