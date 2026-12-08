#pragma once

#include "guest_geometry.h"
#include "path-commands.h"
#include "../../native/core/vector/vector.h"

namespace peach_vector::svg {
inline bool rasterSource(std::string_view href, std::string_view& payload) {
  constexpr std::string_view prefix = "data:image/", marker = ";base64,";
  if (!href.starts_with(prefix)) return false;
  href.remove_prefix(prefix.size());
  const auto end = href.find(marker);
  if (!end || end == href.npos) return false;
  for (char c : href.substr(0, end))
    if (!(c >= 'a' && c <= 'z') && !(c >= 'A' && c <= 'Z') && !(c >= '0' && c <= '9') &&
        c != '_' && c != '+' && c != '.' && c != '-') return false;
  payload = href.substr(end + marker.size());
  return !payload.empty() && payload.find_first_of("\r\n") == payload.npos &&
      payload.find("\xe2\x80\xa8") == payload.npos && payload.find("\xe2\x80\xa9") == payload.npos;
}

inline bool decodeRaster(std::string_view encoded, std::vector<uint8_t>& bytes) {
  static constexpr int8_t kInvalid = -1, kSpace = -2, kPadding = -3;
  static constexpr auto digits = [] {
    std::array<int8_t, 256> values;
    values.fill(kInvalid);
    for (int i = 0; i < 26; ++i) {
      values['A' + i] = i;
      values['a' + i] = i + 26;
    }
    for (int i = 0; i < 10; ++i) values['0' + i] = i + 52;
    values['+'] = 62;
    values['/'] = 63;
    values['='] = kPadding;
    for (const char c : {' ', '\t', '\r', '\n', '\f'}) values[c] = kSpace;
    return values;
  }();
  uint32_t bits = 0;
  unsigned available = 0;
  size_t count = 0, padding = 0;
  for (const unsigned char c : encoded) {
    const int digit = digits[c];
    if (digit < 0) {
      if (digit == kSpace) continue;
      if (digit != kPadding) return false;
      ++padding;
      continue;
    }
    if (padding) return false;
    ++count;
    bits = (bits << 6) | unsigned(digit);
    available += 6;
    if (available >= 8) {
      available -= 8;
      bytes.push_back(uint8_t(bits >> available));
    }
  }
  return count % 4 != 1 && (!padding || (padding < 3 && (count + padding) % 4 == 0));
}

template<class Host>
bool encodeSource(Host& h, typename Host::Value input, PathCommands& paths,
                  std::vector<double>& words, std::string& error) {
  using Value = typename Host::Value;
  const auto root = input["attributes"];
  const auto box = viewBox(text(h, root["viewBox"]));
  if (box && (!(*box)[2] || !(*box)[3])) return true;
  const auto header = [&](const std::array<double, 4>& dims, Value props) {
    words.insert(words.end(), dims.begin(), dims.end());
    const auto aspect = aspectRatio(text(h, props["preserveAspectRatio"]));
    words.insert(words.end(), aspect.begin(), aspect.end());
  };
  words.push_back(kSvgSource);
  header(box.value_or(std::array{0., 0., 0., 0.}), root);
  const auto dimension = [&](const char* name) {
    const double n = numeric(h, input[name]);
    return n < 0 ? 0 : n;
  };
  words.insert(words.end(), {0, dimension("width"), dimension("height")});
  struct Children { Value list; uint32_t index, size; size_t parent; };
  std::vector<Children> stack;
  const auto descend = [&](Value list, size_t parent) {
    stack.push_back({list, 0, h.arrayLength(list), parent});
  };
  constexpr size_t noParent = size_t(-1);
  descend(input["nodes"], noParent);
  while (!stack.empty() && !h.failed()) {
    auto& level = stack.back();
    if (level.index == level.size) {
      if (level.parent != noParent) words[level.parent] = double(words.size() - level.parent);
      stack.pop_back();
      continue;
    }
    const auto node = level.list[level.index++];
    const auto reference = node["styleReference"];
    if (h.isUndefined(reference)) continue;
    const auto props = node["props"];
    const auto kind = text(h, node["kind"]);
    const auto start = words.size();
    words.insert(words.end(), {0, h.number(reference)});
    const auto matrix = [&](const char* name) {
      const auto m = readTransform(h, props[name], true, error).value_or(identity);
      words.insert(words.end(), m.begin(), m.end());
      error.clear();
    };
    matrix("transform");
    matrix("gradientTransform");
    header(viewBox(text(h, props["viewBox"])).value_or(std::array{0., 0., 0., 0.}), props);
    words.insert(words.end(), {0, 0});
    if (kind == "path") {
      const auto path = props["d"];
      if (h.isString(path)) {
        const auto data = paths.get(h.string(path));
        if (!data) { error = "unexpanded vector path command"; return false; }
        words.insert(words.end(), data->begin(), data->end());
      }
    } else if (kind == "polyline" || kind == "polygon") {
      const auto source = props["points"];
      const auto firstPoint = words.size();
      if (h.isString(source)) {
        std::vector<double> points;
        if (numberList(spaces(h.string(source)), false, points) && points.size() % 2 == 0) {
          for (size_t i = 0; i < points.size(); i += 2)
            words.insert(words.end(), {double(i ? PEACH_VECTOR_LINE : PEACH_VECTOR_MOVE),
                                       2, points[i], points[i + 1]});
        }
      } else if (h.isArray(source)) {
        const auto size = h.arrayLength(source);
        bool valid = size % 2 == 0;
        for (uint32_t i = 0; i < size && !h.failed(); ++i) {
          const double coordinate = h.coerceNumber(source[i]);
          valid &= std::isfinite(coordinate);
          if (valid) words.push_back(coordinate);
        }
        if (valid && !h.failed()) {
          words.insert(words.end(), size, 0.0);
          // expand backward so the pending coordinates stay intact.
          for (size_t i = size; i > 0; i -= 2) {
            const double x = words[firstPoint + i - 2];
            const double y = words[firstPoint + i - 1];
            const size_t command = firstPoint + (i - 2) * 2;
            words[command] = i == 2 ? PEACH_VECTOR_MOVE : PEACH_VECTOR_LINE;
            words[command + 1] = 2;
            words[command + 2] = x;
            words[command + 3] = y;
          }
        } else {
          words.resize(firstPoint);
        }
      }
      if (kind == "polygon" && words.size() > firstPoint) words.insert(words.end(), {PEACH_VECTOR_CLOSE, 0});
    } else if (kind == "image") {
      auto ref = props["href"];
      if (h.isUndefined(ref) || h.isNull(ref)) ref = props["xlinkHref"];
      const auto href = text(h, ref);
      std::string_view data;
      if (rasterSource(href, data)) {
        std::vector<uint8_t> bytes;
        if (!decodeRaster(data, bytes)) { error = "invalid base64 image"; return false; }
        words[start + 20] = double(bytes.size());
        appendPackedBytes(words, bytes);
      }
    }
    words[start + 21] = double(words.size() - start - kSvgNodeHeader);
    if (h.failed()) return false;
    descend(node["children"], start);
  }
  return !h.failed();
}
}
