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
  const auto& slot = v["index"];
  const auto& value = v["value"];
  return object(v) && text(v["name"]) && (isNull(slot) || index(slot)) && (isNull(value) || text(value));
}
bool resource(const Value& v, const std::string& type) {
  const auto& kind = v["kind"];
  if (!object(v) || !oneOf(kind, {"buffer", "texture", "sampler"}) ||
      !index(v["index"]) || !index(v["group"]) || !index(v["binding"])) return false;
  const bool sampler = kind.text == "sampler";
  const bool buffer = kind.text == "buffer";
  const auto& format = v["textureFormatBinding"];
  const auto& slot = v["textureFormatIndex"];
  const auto& offsets = v["sampleOffsets"];
  if ((format.defined() && (buffer || !index(format))) ||
      (slot.defined() && (!format.defined() || !index(slot) || slot.number >= 128)) ||
      (offsets.defined() && (!sampler || !every(offsets, index)))) return false;
  for (auto key : {"comparisonBinding", "depthBinding", "depthFilterBinding"}) {
    const auto& binding = v[key];
    if (binding.defined() && (!sampler || !index(binding))) return false;
  }
  const auto& faces = v["cubeFaceBinding"];
  const auto& minimum = v["minBindingSize"];
  const auto& pairs = v["writeMips"];
  if (pairs.defined()) {
    if (kind.text != "texture" || type.rfind("texture_storage_", 0) ||
        !every(pairs, index, 30) || pairs.items.empty() || pairs.items.size() % 2) return false;
    unsigned levels = 0;
    for (size_t i = 0; i < pairs.items.size(); i += 2) {
      const auto level = pairs[i].number;
      if (level < 1 || level > 15 || pairs[i + 1].number > UINT32_MAX) return false;
      const auto bit = 1u << static_cast<unsigned>(level);
      if (levels & bit) return false;
      levels |= bit;
    }
  }
  return (!v.has("unused") || yes(v["unused"])) &&
      (!v.has("lodOnly") || (sampler && format.defined() && yes(v["lodOnly"]))) &&
      (!faces.defined() || (kind.text == "texture" && index(faces))) &&
      (!minimum.defined() || (buffer && index(minimum))) &&
      (!v.has("depthOnly") || (yes(v["depthOnly"]) && (v.has("depthBinding") || v.has("depthFilterBinding")))) &&
      (!v.has("pointer") || (buffer && yes(v["pointer"]) && text(v["mslType"]) &&
        index(v["elementStride"]) && index(v["sourceElementStride"])));
}
bool samplerState(const Value& v) {
  if (!object(v)) return false;
  for (auto key : {"magFilter", "minFilter", "mipmapFilter"})
    if (!oneOf(v.get(key), {"nearest", "linear"})) return false;
  for (auto key : {"addressModeU", "addressModeV", "addressModeW"})
    if (!oneOf(v.get(key), {"clamp-to-edge", "repeat", "mirror-repeat"})) return false;
  const auto& lodMin = v.get("lodMinClamp");
  const auto& lodMax = v.get("lodMaxClamp");
  const auto& compare = v["compare"];
  const auto& aniso = v["maxAnisotropy"];
  const bool validMin = !lodMin.defined() || (lodMin.kind == PEACH_SERVICE_NUMBER && std::isfinite(lodMin.number) && lodMin.number >= 0);
  const double minLod = lodMin.defined() ? lodMin.number : 0.0;
  const bool validMax = !lodMax.defined() || (lodMax.kind == PEACH_SERVICE_NUMBER && std::isfinite(lodMax.number) && lodMax.number >= minLod);
  return oneOf(v.get("coord"), {"normalized", "pixel"}) &&
      validMin && validMax &&
      (!compare.defined() || oneOf(compare, {"never", "less", "equal", "less-equal", "greater", "not-equal", "greater-equal", "always"})) &&
      (!aniso.defined() || (index(aniso) && aniso.number >= 1));
}
bool sampler(const Value& v) {
  const auto& group = v["group"];
  return object(v) && oneOf(v.get("kind"), {"sampler"}) && index(group) && group.number <= 2 &&
      index(v.get("binding")) && samplerState(v.get("sampler"));
}
bool parameter(const Value& v) {
  const auto& type = v["wgslType"];
  const auto& format = v["textureFormatArgument"];
  const auto& res = v["resource"];
  return object(v) && text(v.get("name")) && text(v.get("mslType")) && text(type) &&
      every(v.get("attributes"), attribute) &&
      (!format.defined() || (yes(format) && type.text == "texture_2d<f32>" && isNull(res))) &&
      (isNull(res) || resource(res, type.text));
}
bool parameters(const Value& v) {
  // AIR expands argument tables into separate buffer, texture and sampler slots.
  if (!every(v, parameter, 32 + 31 + 31 + 16)) return false;
  return v.items.size() <= 32 || std::count_if(v.items.begin(), v.items.end(), [](const Value& p) {
    return isNull(p.get("resource"));
  }) <= 32;
}
bool barycentricMetadata(const Value& v) {
  return object(v) && index(v["location"]) && v["location"].number < 16;
}
bool function(const Value& v) {
  if (!object(v) || !text(v.get("name")) || !text(v.get("qualifier")) || !text(v.get("returnType")) ||
      (v.has("wgslName") && (!text(v.get("wgslName")) || v.get("wgslName").text.empty())) ||
      !text(v.get("mslReturnType")) || (v.get("takesLayer").defined() && !yes(v.get("takesLayer"))) ||
      (v.has("viewportDepth") && (v.get("qualifier").text != "fragment" ||
        !oneOf(v.get("viewportDepth"), {"unused", "position"}))) ||
      (v.has("barycentric") && (v.get("qualifier").text != "fragment" ||
        !barycentricMetadata(v.get("barycentric")))) ||
      (v.has("pointEntry") && (v.get("qualifier").text != "vertex" ||
        !text(v.get("pointEntry")) || v.get("pointEntry").text.empty())) ||
      (v.has("pointRaster") && (v.get("qualifier").text != "vertex" || !yes(v.get("pointRaster")))) ||
      (v.has("drawBase") && (v.get("qualifier").text != "vertex" || !yes(v.get("drawBase")))) ||
      (v.has("viewportArrayIndex") && (v.get("qualifier").text != "vertex" ||
        !text(v.get("viewportArrayIndex")) || v.get("viewportArrayIndex").text.empty())) ||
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
  const auto& type = v["type"];
  const auto& access = v["access"];
  return object(v) && index(v.get("group")) && index(v.get("binding")) && text(v.get("name")) &&
      text(type) && text(v.get("dataType")) && text(v.get("visibility")) &&
      ((!access.defined() && type.text != "storage") || oneOf(access, {"read", "read_write"}));
}
bool bdaMetadata(const Value& v) {
  if (!object(v) || !oneOf(v["access"], {"read", "read_write", "atomic"})) return false;
  const auto& tg = v["tableGroup"], &tb = v["tableBinding"];
  const auto& hg = v["heapGroup"], &hb = v["heapBinding"];
  return index(tg) && tg.number == 1 && index(tb) && tb.number == 48 &&
      ((!hg.defined() && !hb.defined()) || (index(hg) && hg.number == 1 && index(hb) && hb.number == 49)) &&
      every(v["directBuffers"], index, 32) &&
      (!v.has("fragmentDirectBuffers") || every(v["fragmentDirectBuffers"], index, 32));
}
bool stageField(const Value& v) {
  return object(v) && index(v["location"]) && index(v["offset"]) && text(v["type"]) && !v["type"].text.empty();
}
bool stageInMetadata(const Value& v) {
  return object(v) && index(v["group"]) && v["group"].number == 1 &&
      index(v["binding"]) && v["binding"].number == 50 &&
      index(v["stride"]) && every(v["fields"], stageField, 64);
}
bool tessMetadata(const Value& v) {
  if (!object(v) || !oneOf(v["patchType"], {"quad", "triangle"}) ||
      !index(v["controlPoints"]) || !index(v["vertsGroup"]) || v["vertsGroup"].number != 1 ||
      !index(v["vertsBinding"]) || v["vertsBinding"].number != 50) return false;
  if (v.has("patchInBinding") &&
      (!index(v["patchInBinding"]) || v["patchInBinding"].number != 51 ||
       !index(v["patchInStride"]) || !every(v["patchInFields"], stageField, 64))) return false;
  if (v.has("cpInBinding") &&
      (!index(v["cpInBinding"]) || v["cpInBinding"].number != 52 ||
       !index(v["cpInStride"]) || !every(v["cpInFields"], stageField, 64))) return false;
  return true;
}
bool meshField(const Value& v) {
  return object(v) &&
      oneOf(v["kind"], {"position", "point_size", "clip_distance", "data",
                        "primitive_id", "layer", "viewport", "culled"}) &&
      (!v.has("slot") || index(v["slot"])) &&
      (!v.has("semantic") || text(v["semantic"])) &&
      index(v["offset"]) && index(v["bytes"]) && text(v["type"]) && !v["type"].text.empty();
}
bool objectMetadata(const Value& v) {
  if (!object(v) || !index(v["dispatchGroup"]) || v["dispatchGroup"].number != 1 ||
      !index(v["dispatchBinding"]) || v["dispatchBinding"].number != 54) return false;
  if (v.has("payloadBinding") &&
      (!index(v["payloadGroup"]) || v["payloadGroup"].number != 1 ||
       !index(v["payloadBinding"]) || v["payloadBinding"].number != 53 ||
       !index(v["payloadBytes"]) || !index(v["payloadStride"]))) return false;
  return true;
}
bool meshMetadata(const Value& v) {
  if (!object(v) || !oneOf(v["topology"], {"point", "line", "triangle"}) ||
      !index(v["maxVertices"]) || !index(v["maxPrimitives"]) ||
      !index(v["vertexStride"]) || !index(v["primitiveStride"]) ||
      !index(v["countsGroup"]) || v["countsGroup"].number != 1 ||
      !index(v["countsBinding"]) || v["countsBinding"].number != 54 ||
      !every(v["vertexFields"], meshField, 64) || !every(v["primitiveFields"], meshField, 64)) return false;
  if (v.has("vertsBinding") &&
      (!index(v["vertsGroup"]) || v["vertsGroup"].number != 1 ||
       !index(v["vertsBinding"]) || v["vertsBinding"].number != 55)) return false;
  if (v.has("primsBinding") &&
      (!index(v["primsGroup"]) || v["primsGroup"].number != 1 ||
       !index(v["primsBinding"]) || v["primsBinding"].number != 56)) return false;
  if (v.has("indicesBinding") &&
      (!index(v["indicesGroup"]) || v["indicesGroup"].number != 1 ||
       !index(v["indicesBinding"]) || v["indicesBinding"].number != 57)) return false;
  if (v.has("payloadBinding") &&
      (!index(v["payloadGroup"]) || v["payloadGroup"].number != 1 ||
       !index(v["payloadBinding"]) || v["payloadBinding"].number != 53 ||
       !index(v["payloadBytes"]))) return false;
  return true;
}
bool msArrayEntry(const Value& v) {
  return object(v) && index(v["index"]) && index(v["slot"]) && v["slot"].number < 32 &&
      index(v["group"]) && v["group"].number <= 2 && index(v["binding"]);
}
bool msArrayMetadata(const Value& v) {
  return object(v) && index(v["group"]) && v["group"].number == 1 &&
      index(v["binding"]) && (v["binding"].number == 58 || v["binding"].number == 64) &&
      every(v["textures"], msArrayEntry, 32);
}
bool atomicTextureEntry(const Value& v) {
  return object(v) && index(v["index"]) && index(v["slot"]) && v["slot"].number < 8 &&
      index(v["group"]) && v["group"].number <= 2 && index(v["binding"]);
}
bool atomicTexturesMetadata(const Value& v) {
  return object(v) && index(v["group"]) && v["group"].number == 1 &&
      index(v["binding"]) && (v["binding"].number == 59 || v["binding"].number == 63) &&
      every(v["textures"], atomicTextureEntry, 8);
}
bool samplerCompareMetadata(const Value& v) {
  return object(v) && index(v["group"]) && v["group"].number == 1 &&
      index(v["binding"]) && (v["binding"].number == 60 || v["binding"].number == 62);
}
bool accelStructEntry(const Value& v) {
  return object(v) && index(v["index"]) && index(v["group"]) && v["group"].number <= 2 &&
      index(v["binding"]);
}
bool accelerationStructuresMetadata(const Value& v) {
  return every(v, accelStructEntry, 16);
}
bool tensorSlot(const Value& v) {
  return object(v) && index(v["index"]) && v["index"].number < 31 && index(v["slot"]) && v["slot"].number < 8;
}
bool tensorsMetadata(const Value& v) {
  return object(v) && index(v["group"]) && v["group"].number == 1 &&
      index(v["binding"]) && (v["binding"].number == 65 || v["binding"].number == 66) &&
      every(v["slots"], tensorSlot, 8);
}
bool amplificationMetadata(const Value& v) {
  return object(v) && index(v["group"]) && v["group"].number == 1 &&
      index(v["binding"]) && v["binding"].number == 67;
}
}
bool validMetalReflection(const Value& value, bool requireBindings) {
  return every(value["functions"], function) &&
      ((!requireBindings && !value.has("bindings")) || every(value["bindings"], binding));
}
WireResult readMetalMetadata(const Value& value) {
  const auto& shader = value.get("shader");
  const auto& version = value["version"];
  if (!object(value) || version.kind != PEACH_SERVICE_NUMBER || version.number != 4 ||
      !object(shader) || !validMetalReflection(value, true)) return {{}, kMalformedMetalMetadata};
  if (value.has("bda") && !bdaMetadata(value["bda"])) return {{}, kMalformedMetalMetadata};
  if (value.has("stageIn") && !stageInMetadata(value["stageIn"])) return {{}, kMalformedMetalMetadata};
  if (value.has("tessellation") && !tessMetadata(value["tessellation"])) return {{}, kMalformedMetalMetadata};
  if (value.has("object") && !objectMetadata(value["object"])) return {{}, kMalformedMetalMetadata};
  if (value.has("mesh") && !meshMetadata(value["mesh"])) return {{}, kMalformedMetalMetadata};
  if (value.has("msArray") && !msArrayMetadata(value["msArray"])) return {{}, kMalformedMetalMetadata};
  if (value.has("fragmentMsArray") && !msArrayMetadata(value["fragmentMsArray"])) return {{}, kMalformedMetalMetadata};
  if (value.has("atomicTextures") && !atomicTexturesMetadata(value["atomicTextures"])) return {{}, kMalformedMetalMetadata};
  if (value.has("fragmentAtomicTextures") && !atomicTexturesMetadata(value["fragmentAtomicTextures"]))
    return {{}, kMalformedMetalMetadata};
  if (value.has("samplerCompare") && !samplerCompareMetadata(value["samplerCompare"])) return {{}, kMalformedMetalMetadata};
  if (value.has("fragmentSamplerCompare") && !samplerCompareMetadata(value["fragmentSamplerCompare"]))
    return {{}, kMalformedMetalMetadata};
  if (value.has("accelerationStructures") && !accelerationStructuresMetadata(value["accelerationStructures"]))
    return {{}, kMalformedMetalMetadata};
  if (value.has("fragmentAccelerationStructures") && !accelerationStructuresMetadata(value["fragmentAccelerationStructures"]))
    return {{}, kMalformedMetalMetadata};
  for (auto key : {"tensors", "fragmentTensors"})
    if (value.has(key) && !tensorsMetadata(value[key])) return {{}, kMalformedMetalMetadata};
  if (value.has("amplificationId") && !amplificationMetadata(value["amplificationId"]))
    return {{}, kMalformedMetalMetadata};
  if (value.has("barycentric") && !barycentricMetadata(value["barycentric"]))
    return {{}, kMalformedMetalMetadata};
  for (auto key : {"visibleFunctions", "intersectionFunctions"})
    if (value.has(key) && !every(value[key], text)) return {{}, kMalformedMetalMetadata};
  auto entries = Value::object();
  for (auto key : {"vertexEntry", "fragmentEntry", "computeEntry"}) {
    const auto& entry = shader[key];
    if (!isNull(entry) && !text(entry)) return {{}, kMalformedMetalMetadata};
    entries.set(key, entry);
  }
  auto metadata = Value::object();
  metadata.set("version", 4.0).set("shader", std::move(entries));
  for (auto key : {"functions", "bindings"}) metadata.set(key, value[key]);
  for (auto key : {"bda", "stageIn", "tessellation", "object", "mesh",
                   "msArray", "fragmentMsArray", "atomicTextures", "fragmentAtomicTextures",
                   "samplerCompare", "fragmentSamplerCompare",
                   "accelerationStructures", "fragmentAccelerationStructures",
                   "tensors", "fragmentTensors", "amplificationId", "barycentric",
                   "visibleFunctions", "intersectionFunctions"}) {
    if (value.has(key)) metadata.set(key, value[key]);
  }
  return {std::move(metadata)};
}
}
#pragma clang attribute pop
