// off the paint path: compiled for size in every build, as the gpu builds already are (the cpu build is -O3)
#pragma clang attribute push (__attribute__((minsize)), apply_to = function)
#include "wire_contract.h"

namespace peach::services {
namespace {
bool object(const Value& v) { return v.kind == PEACH_SERVICE_OBJECT; }
bool text(const Value& v) { return v.kind == PEACH_SERVICE_TEXT; }
bool isNull(const Value& v) { return v.kind == PEACH_SERVICE_NULL; }
bool index(const Value& v) { return v.kind == PEACH_SERVICE_NUMBER && std::isfinite(v.number) && std::floor(v.number) == v.number && v.number >= 0 && v.number <= 9007199254740991.0; }
bool yes(const Value& v) { return v.kind == PEACH_SERVICE_BOOLEAN && v.number == 1; }
bool oneOf(const Value& v, std::initializer_list<const char*> values) {
  return text(v) && std::any_of(values.begin(), values.end(), [&](const char* item) { return v.text == item; });
}
bool every(const Value& v, bool (*check)(const Value&), size_t limit = SIZE_MAX) {
  return v.kind == PEACH_SERVICE_ARRAY && v.items.size() <= limit && std::all_of(v.items.begin(), v.items.end(), check);
}
bool attribute(const Value& v) {
  return object(v) && text(v.get("name")) && (isNull(v.get("index")) || index(v.get("index"))) &&
      (isNull(v.get("value")) || text(v.get("value")));
}
bool resource(const Value& v) {
  return object(v) && oneOf(v.get("kind"), {"buffer", "texture", "sampler"}) && index(v.get("index")) &&
      index(v.get("group")) && index(v.get("binding")) &&
      (!v.get("unused").defined() || yes(v.get("unused"))) &&
      (!v.get("sampleOffsets").defined() || (v.get("kind").text == "sampler" && every(v.get("sampleOffsets"), index))) &&
      (!v.get("textureFormatBinding").defined() || (v.get("kind").text != "buffer" && index(v.get("textureFormatBinding")))) &&
      (!v.has("lodOnly") || (v.get("kind").text == "sampler" && v.has("textureFormatBinding") && yes(v.get("lodOnly")))) &&
      (!v.get("textureFormatIndex").defined() || (v.get("textureFormatBinding").defined() && index(v.get("textureFormatIndex")) && v.get("textureFormatIndex").number < 128)) &&
      (!v.get("cubeFaceBinding").defined() || (v.get("kind").text == "texture" && index(v.get("cubeFaceBinding")))) &&
      (!v.get("comparisonBinding").defined() || (v.get("kind").text == "sampler" && index(v.get("comparisonBinding")))) &&
      (!v.get("depthBinding").defined() || (v.get("kind").text == "sampler" && index(v.get("depthBinding")))) &&
      (!v.get("minBindingSize").defined() || (v.get("kind").text == "buffer" && index(v.get("minBindingSize")))) &&
      (!v.get("depthFilterBinding").defined() || (v.get("kind").text == "sampler" && index(v.get("depthFilterBinding")))) &&
      (!v.get("depthOnly").defined() ||
        ((v.get("depthBinding").defined() || v.get("depthFilterBinding").defined()) && yes(v.get("depthOnly")))) &&
      (!v.get("pointer").defined() || (yes(v.get("pointer")) && v.get("kind").text == "buffer" &&
        text(v.get("mslType")) && index(v.get("elementStride")) && index(v.get("sourceElementStride"))));
}
bool samplerState(const Value& v) {
  if (!object(v)) return false;
  for (auto key : {"magFilter", "minFilter", "mipmapFilter"})
    if (!oneOf(v.get(key), {"nearest", "linear"})) return false;
  for (auto key : {"addressModeU", "addressModeV", "addressModeW"})
    if (!oneOf(v.get(key), {"clamp-to-edge", "repeat", "mirror-repeat"})) return false;
  const auto& lod = v.get("lodMaxClamp");
  return oneOf(v.get("coord"), {"normalized", "pixel"}) &&
      (!lod.defined() || (lod.kind == PEACH_SERVICE_NUMBER && lod.number == 0)) &&
      (!v.get("compare").defined() || oneOf(v.get("compare"), {"never", "less", "equal", "less-equal", "greater", "not-equal", "greater-equal", "always"})) &&
      (!v.get("maxAnisotropy").defined() || (index(v.get("maxAnisotropy")) && v.get("maxAnisotropy").number >= 1));
}
bool sampler(const Value& v) {
  return object(v) && oneOf(v.get("kind"), {"sampler"}) && v.get("group").kind == PEACH_SERVICE_NUMBER &&
      (v.get("group").number == 0 || v.get("group").number == 1 || v.get("group").number == 2) &&
      index(v.get("binding")) && samplerState(v.get("sampler"));
}
bool parameter(const Value& v) {
  return object(v) && text(v.get("name")) && text(v.get("mslType")) && text(v.get("wgslType")) &&
      every(v.get("attributes"), attribute) &&
      (!v.get("textureFormatArgument").defined() || (yes(v.get("textureFormatArgument")) &&
        v.get("wgslType").text == "texture_2d<f32>" && isNull(v.get("resource")))) &&
      (isNull(v.get("resource")) || resource(v.get("resource")));
}
bool parameters(const Value& v) {
  // AIR expands argument tables into separate buffer, texture and sampler slots.
  if (!every(v, parameter, 32 + 31 + 31 + 16)) return false;
  return v.items.size() <= 32 || std::count_if(v.items.begin(), v.items.end(), [](const Value& p) {
    return isNull(p.get("resource"));
  }) <= 32;
}
bool function(const Value& v) {
  if (!object(v) || !text(v.get("name")) || !text(v.get("qualifier")) || !text(v.get("returnType")) ||
      (v.has("wgslName") && (!text(v.get("wgslName")) || v.get("wgslName").text.empty())) ||
      !text(v.get("mslReturnType")) || (v.get("takesLayer").defined() && !yes(v.get("takesLayer"))) ||
      (v.has("viewportDepth") && (v.get("qualifier").text != "fragment" ||
        !oneOf(v.get("viewportDepth"), {"unused", "position"}))) ||
      (v.has("pointEntry") && (v.get("qualifier").text != "vertex" ||
        !text(v.get("pointEntry")) || v.get("pointEntry").text.empty())) ||
      (v.has("pointRaster") && (v.get("qualifier").text != "vertex" || !yes(v.get("pointRaster")))) ||
      (v.has("drawBase") && (v.get("qualifier").text != "vertex" || !yes(v.get("drawBase")))) ||
      !parameters(v.get("parameters")) ||
      (v.get("resources").defined() && !every(v.get("resources"), sampler)) ||
      !every(v.get("attributes"), attribute, 64) || (v.has("hostName") && !text(v.get("hostName"))) ||
      (v.has("annotations") && v.get("annotations").kind != PEACH_SERVICE_ARRAY)) return false;
  const auto& annotations = v.get("annotations").items;
  size_t next = 0;
  const Value* host = nullptr;
  for (const auto& a : v.get("attributes").items) {
    if (isNull(a.get("value"))) continue;
    if (next == annotations.size()) return false;
    const auto& entry = annotations[next++];
    if (!object(entry) || !entry.get("key").same(a.get("name")) ||
        !entry.get("value").same(a.get("value"))) return false;
    if (!host && a.get("name").text == "host_name") host = &a;
  }
  if (next != annotations.size()) return false;
  return host ? v.get("hostName").same(host->get("value")) : !v.has("hostName");
}
bool binding(const Value& v) {
  return object(v) && index(v.get("group")) && index(v.get("binding")) && text(v.get("name")) &&
      text(v.get("type")) && text(v.get("dataType")) && text(v.get("visibility")) &&
      (!v.get("access").defined() || oneOf(v.get("access"), {"read", "read_write"})) &&
      (v.get("type").text != "storage" || oneOf(v.get("access"), {"read", "read_write"}));
}
}
WireResult readMetalMetadata(const Value& value) {
  const auto& shader = value.get("shader");
  bool valid = object(value) && value.get("version").kind == PEACH_SERVICE_NUMBER && value.get("version").number == 4 && object(shader);
  for (auto key : {"vertexEntry", "fragmentEntry", "computeEntry"}) valid = valid && (isNull(shader.get(key)) || text(shader.get(key)));
  if (!valid || !every(value.get("functions"), function) || !every(value.get("bindings"), binding))
    return {{}, "Metal compiler returned malformed schema-v4 metadata"};
  return {record({{"version", 4.0}, {"shader", record({{"vertexEntry", shader.get("vertexEntry")}, {"fragmentEntry", shader.get("fragmentEntry")}, {"computeEntry", shader.get("computeEntry")}})}, {"functions", value.get("functions")}, {"bindings", value.get("bindings")}})};
}
}
#pragma clang attribute pop
