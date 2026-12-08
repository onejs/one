#ifndef PEACH_SCENE_PROBES_H_
#define PEACH_SCENE_PROBES_H_

#include "scene_paint_matrix.h"
#include "paint/paint_facts.h"
#include "core/style/style_store.h"
#include "core/style/transform_style.h"
#include <algorithm>
#include <cstdio>
#include <cstring>
#include <map>
#include <string_view>

namespace peach_scene_probe {

inline std::string number(double value) {
  if (!std::isfinite(value)) return "null";
  char bytes[32];
  std::snprintf(bytes, sizeof(bytes), "%.17g", value == 0 ? 0 : value);
  return bytes;
}
inline std::string jsonQuoted(const std::string& value) {
  std::string out = "\"";
  for (unsigned char c : value) {
    if (c == '"' || c == '\\') { out += '\\'; out += c; }
    else if (c < 32) {
      char bytes[7];
      std::snprintf(bytes, sizeof(bytes), "\\u%04x", c);
      out += bytes;
    } else out += c;
  }
  return out + '"';
}
struct Record {
  int tag = -1;
  bool image = false, file = false, pending = false, named = false;
  std::string testId, symbol, gate;
};
inline std::unordered_map<int, Record> imported;
inline std::string output;
inline void retire(int slot) { if (!imported.empty()) imported.erase(slot); }

inline Record authored(int slot, bool detailed = true) {
  using namespace peach_scene;
  using namespace peach_paint;
  const auto& node = nodeFacts(slot);
  const auto& style = styleFacts(slot);
  const auto& prop = nodeProps(slot);
  const auto key = [&](const char* name) -> const PaintValue& {
    const auto* found = style.key(paintField(name));
    static const PaintValue empty;
    return found ? found->value : empty;
  };
  Record out;
  out.tag = node.tag;
  out.testId = prop.get("testID").text;
  out.named = node.flags & kNodeNamed;
  out.image = node.kind == paintField("image");
  out.file = out.image && (node.flags & kNodeFileImage);
  out.pending = node.flags & kNodeSymbolPending;
  out.symbol = node.flags & kNodeSymbolNamed ? jsonQuoted(prop.get("sfSymbolName").text) : "null";
  if (!detailed) return out;
  const double* d = scene_doubles + slot * kF64Stride;
  std::string transform, leased;
  std::map<std::string, double> numeric;
  for (const auto& entry : peach_style_store::numericTransformEntries(slot))
    numeric[entry.first] = entry.second;
  for (const auto& [name, n] : numeric) {
    if (!transform.empty()) transform += ',';
    transform += jsonQuoted(name) + ':' + number(n);
  }
  for (const auto& lease : style.leases) {
    if (lease.retirement) continue;
    for (const auto name : lease.names) {
      if (!leased.empty()) leased += ',';
      leased += jsonQuoted(paintStrings[lease.family] + ':' + paintStrings[name]);
    }
  }
  const auto opacity = style.key(paintField("opacity")) ? number(d[kOpacity]) : "null";
  out.gate = "{\"viewTag\":" + number(node.tag) +
    ",\"type\":" + jsonQuoted(prop.get("__type").text) +
    ",\"testID\":" + (out.named ? jsonQuoted(out.testId) : "null") +
    ",\"hidden\":" + ((node.flags & kNodeHidden) ? "true" : "false") +
    ",\"display\":" + (key("display").kind == kString ? jsonQuoted(key("display").text) : "null") +
    ",\"opacity\":" + opacity +
    ",\"wireframeHidden\":" + (key("_wireframeHidden").kind == kBoolean && key("_wireframeHidden").number ? "true" : "false") +
    ",\"wireframeWallpaper\":" + (key("_wireframeWallpaper").kind == kBoolean && key("_wireframeWallpaper").number ? "true" : "false") +
    ",\"transform\":{" + transform + "},\"leasedKeys\":[" + leased + "]}";
  return out;
}
inline std::string presentation(int slot) {
  using namespace peach_scene;
  double scale = 1;
  for (int current = slot; current >= 0; current = scene_integers[current * kI32Stride + kParent]) {
    if (!(scene_integers[current * kI32Stride + kFlags] & kTransform)) continue;
    double matrix[9];
    paintMatrix(current, 0, 0, matrix);
    const double sx = std::hypot(matrix[0], matrix[3]), sy = std::hypot(matrix[1], matrix[4]);
    scale = std::isnan(sx) || std::isnan(sy) ? NAN : std::min({scale, sx, sy});
  }
  const double* d = scene_doubles + slot * kF64Stride;
  return "{\"width\":" + number(d[kWidth]) + ",\"height\":" + number(d[kHeight]) + ",\"scale\":" + number(scale) + '}';
}

std::string geometry(int slot);

inline void append(std::string& out, const std::string& text) {
  out += std::to_string(text.size()) + ':' + text;
}
inline std::string encode(const Record& record) {
  std::string out;
  append(out, std::to_string(record.tag));
  append(out, std::to_string(record.image | (record.file << 1) | (record.pending << 2) | (record.named << 3)));
  for (const auto* field : {&record.testId, &record.symbol, &record.gate}) append(out, *field);
  return out;
}
inline bool decode(const uint8_t* bytes, size_t size, Record& record) {
  std::string_view input(reinterpret_cast<const char*>(bytes), size);
  std::string fields[5];
  for (auto& field : fields) {
    size_t length = 0, digits = 0;
    while (digits < input.size() && input[digits] >= '0' && input[digits] <= '9') {
      length = length * 10 + input[digits++] - '0';
      if (length > size) return false;
    }
    if (!digits || digits >= input.size() || input[digits] != ':' || length > input.size() - digits - 1) return false;
    input.remove_prefix(digits + 1);
    field.assign(input.data(), length);
    input.remove_prefix(length);
  }
  if (!input.empty()) return false;
  char* end;
  const long tag = std::strtol(fields[0].c_str(), &end, 10);
  if (end == fields[0].c_str() || *end || tag < -1 || tag > INT32_MAX) return false;
  record.tag = tag;
  const long flags = std::strtol(fields[1].c_str(), &end, 10);
  if (end == fields[1].c_str() || *end || flags < 0 || flags > 15 || fields[4].rfind("{\"viewTag\":", 0) != 0 || fields[4].back() != '}') return false;
  record.image = flags & 1; record.file = flags & 2; record.pending = flags & 4; record.named = flags & 8;
  record.testId = std::move(fields[2]); record.symbol = std::move(fields[3]);
  record.gate = std::move(fields[4]);
  return true;
}
inline Record read(int slot, bool detailed = true) {
  const auto found = imported.find(slot);
  if (found == imported.end()) return authored(slot, detailed);
  const auto& source = found->second;
  return {source.tag, source.image, source.file, source.pending, source.named,
    source.testId, source.symbol, detailed ? source.gate : ""};
}
inline std::string chain(int slot) {
  using namespace peach_scene;
  std::vector<int> ancestors;
  for (int at = slot; at >= 0; at = scene_integers[at * kI32Stride + kParent]) ancestors.push_back(at);
  std::string out;
  for (auto it = ancestors.rbegin(); it != ancestors.rend(); ++it) {
    if (!out.empty()) out += ',';
    auto gate = read(*it).gate;
    gate.pop_back();
    gate.insert(1, "\"nodeId\":" + number(scene_integers[*it * kI32Stride + kTag]) + ",");
    out += gate + geometry(*it);
  }
  return '[' + out + ']';
}
inline std::string query(int root, int mode, std::string_view target) {
  using namespace peach_scene;
  int count = 0, images = 0, files = 0, pendingSymbols = 0, selected = -1;
  const int tag = mode == 3 ? std::strtol(std::string(target).c_str(), nullptr, 10) : -1;
  std::vector<int> pending{root};
  std::string symbols;
  while (!pending.empty()) {
    const int slot = pending.back(); pending.pop_back();
    if (slot < 0 || scene_integers[slot * kI32Stride + kTextRole] == kTextFragment) continue;
    const auto record = read(slot, false);
    if ((mode == 2 && record.named && record.testId == target) || (mode == 3 && record.tag == tag)) { selected = slot; break; }
    if (mode == 1) { ++count; images += record.image; files += record.file; }
    if (mode == 1 && record.pending) {
      if (++pendingSymbols <= 16) {
        if (!symbols.empty()) symbols += ',';
        symbols += "{\"nodeId\":" + number(scene_integers[slot * kI32Stride + kTag]) + ",\"name\":" +
          record.symbol + ",\"paintGates\":" + chain(slot) + '}';
      }
    }
    std::vector<int> children;
    for (int child = scene_integers[slot * kI32Stride + kFirstChild]; child >= 0;
         child = scene_integers[child * kI32Stride + kNextSibling]) children.push_back(child);
    if (mode == 1) pending.insert(pending.end(), children.begin(), children.end());
    else pending.insert(pending.end(), children.rbegin(), children.rend());
  }
  std::string press, authoredPress = "null";
  if (selected >= 0) {
    using namespace peach_paint;
    const auto* fill = styleFacts(selected).key(paintField("backgroundColor"));
    if (fill && fill->value.kind == kString) authoredPress = jsonQuoted(fill->value.text);
    if (fill && fill->value.kind == kNumber) authoredPress = number(fill->value.number);
    press = '[' + number(scene_doubles[selected * kF64Stride + kOpacity]);
    // the painted lanes are refreshed during the frame, after tree arrival
    for (bool dark : {false, true}) {
      const auto box = peach_style_store::borderBox(selected, dark);
      for (float color : box.fill) press += ',' + number(color);
    }
    for (int color = 0; color < 8; ++color) press += ',' + number(scene_floats[selected * kF32Stride + kFill + color]);
    press += ']';
  }
  return "{\"gates\":" + (selected < 0 ? "[]" : chain(selected)) +
    ",\"presentation\":" + (selected < 0 ? "null" : presentation(selected)) +
    ",\"press\":" + (selected < 0 ? "null" : jsonQuoted(press)) +
    ",\"authoredPress\":" + authoredPress +
    ",\"nodeCount\":" + number(count) + ",\"imageNodeCount\":" + number(images) +
    ",\"fileImageNodeCount\":" + number(files) + ",\"pendingSymbolCount\":" + number(pendingSymbols) +
    ",\"pendingSymbols\":[" + symbols + "]}";
}
inline void command(int slot, const uint8_t* bytes, size_t size) {
  const int mode = size ? bytes[0] : 0;
  output = mode == 0 ? encode(read(slot)) : query(slot, mode,
    std::string_view(reinterpret_cast<const char*>(bytes + 1), size - 1));
}

}  // namespace peach_scene_probe
#endif
