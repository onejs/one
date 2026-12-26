// off the paint path: compiled for size in every build, as the gpu builds already are (the cpu build is -O3)
#pragma clang attribute push (__attribute__((minsize)), apply_to = function)
#include "wire_contract.h"
#include "metal_texel_layout.h"
#include <bitset>
#include <limits>
#include <map>
#include <string_view>
#ifdef __wasm_simd128__
#include <wasm_simd128.h>
#endif

namespace peach::services {
namespace {
constexpr double kMaxMetalSourceBytes = 2.0 * 1024.0 * 1024.0;
constexpr double kMaxMetalResourceBytes = 16.0 * 1024.0 * 1024.0;
bool object(const Value& v) { return v.kind == PEACH_SERVICE_OBJECT || v.kind == PEACH_SERVICE_ARRAY; }
bool text(const Value& v) { return v.kind == PEACH_SERVICE_TEXT; }
bool hole(const Value& v) { return !v.defined() && v.text == "hole"; }
bool number(const Value& v) { return v.kind == PEACH_SERVICE_NUMBER && std::isfinite(v.number); }
bool integer(const Value& v) { return number(v) && std::floor(v.number) == v.number; }
bool safe(const Value& v) { return integer(v) && std::abs(v.number) <= 9007199254740991.0; }
bool positive(const Value& v) { return safe(v) && v.number > 0; }
bool oneOf(const Value& v, std::initializer_list<const char*> choices) { return text(v) && std::any_of(choices.begin(), choices.end(), [&](auto s) { return v.text == s; }); }
bool base64(const Value& v) {
  if (!text(v) || v.text.size() % 4) return false;
  auto end = v.text.size();
  for (unsigned i = 0; i < 2 && end && v.text[end - 1] == '='; ++i) --end;
  size_t offset = 0;
#ifdef __wasm_simd128__
  for (; offset + 16 <= end; offset += 16) {
    const auto c = wasm_v128_load(v.text.data() + offset);
    const auto letters = wasm_v128_or(wasm_v128_and(wasm_u8x16_ge(c, wasm_i8x16_splat('A')), wasm_u8x16_le(c, wasm_i8x16_splat('Z'))), wasm_v128_and(wasm_u8x16_ge(c, wasm_i8x16_splat('a')), wasm_u8x16_le(c, wasm_i8x16_splat('z'))));
    const auto digits = wasm_v128_and(wasm_u8x16_ge(c, wasm_i8x16_splat('0')), wasm_u8x16_le(c, wasm_i8x16_splat('9')));
    const auto punctuation = wasm_v128_or(wasm_i8x16_eq(c, wasm_i8x16_splat('+')), wasm_i8x16_eq(c, wasm_i8x16_splat('/')));
    if (!wasm_i8x16_all_true(wasm_v128_or(letters, wasm_v128_or(digits, punctuation)))) return false;
  }
#endif
  return std::all_of(v.text.begin() + offset, v.text.begin() + end, [](unsigned char c) { return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '+' || c == '/'; });
}
double base64Length(double bytes) { return std::ceil(bytes / 3) * 4; }
double decodedLength(const std::string& bytes) {
  const auto padding = !bytes.empty() && bytes.back() == '='
      ? (bytes.size() > 1 && bytes[bytes.size() - 2] == '=' ? 2 : 1) : 0;
  return bytes.size() / 4 * 3 - padding;
}
bool compiled(const Value& v, double limit) {
  return base64(v) && decodedLength(v.text) <= limit;
}
bool nonnegative(const Value& v) { return safe(v) && v.number >= 0; }
bool integerColorFormat(const Value& v) {
  return oneOf(v, {"r8uint", "r8sint", "rg8uint", "rg8sint", "r16uint", "r16sint",
      "r32uint", "r32sint", "rg16uint", "rg16sint", "rg32uint", "rg32sint",
      "rgb10a2uint", "rgba8uint", "rgba8sint", "rgba16uint", "rgba16sint",
      "rgba32uint", "rgba32sint"});
}
bool planeColorFormat(const Value& v) {
  return oneOf(v, {"r8unorm", "r8snorm", "rg8unorm", "rg8snorm", "rgba8snorm",
      "r16unorm", "r16snorm", "r16float", "r32float",
      "rg16unorm", "rg16snorm", "rg16float", "rg32float",
      "rgb10a2unorm", "rg11b10ufloat",
      "rgba16unorm", "rgba16snorm", "rgba16float", "rgba32float"}) || integerColorFormat(v);
}
bool colorFormat(const Value& v) {
  return oneOf(v, {"rgba8unorm", "bgra8unorm", "rgba8unorm-srgb", "bgra8unorm-srgb"}) || planeColorFormat(v);
}
std::string colorFormatOr(const Value& v) {
  return v.has("colorFormat") ? v.get("colorFormat").text : "rgba8unorm";
}
bool indexedBytes(const Value& v) {
  return object(v) && nonnegative(v.get("index")) && base64(v.get("bytes")) &&
      v.get("bytes").text.size() <= base64Length(kMaxMetalResourceBytes);
}
double bufferLength(const Value& v) {
  const auto length = decodedLength(v.get("bytes").text);
  if (!v.has("zeroFill")) return length;
  return positive(v.get("zeroFill")) ? length + v.get("zeroFill").number : kMaxMetalResourceBytes + 1;
}
bool resource(const Value& v) { return indexedBytes(v) && v.get("index").number < 31; }
bool isTrue(const Value& value) { return value.kind == PEACH_SERVICE_BOOLEAN && value.truthy(); }
bool validDepthLayer(const Value& v, double count = 1) {
  if (!v.has("depthLayer")) return count == 1;
  const auto& layer = v.get("depthLayer");
  return layer.kind == PEACH_SERVICE_ARRAY && layer.items.size() == 2 &&
      nonnegative(layer.items[0]) && positive(layer.items[1]) && layer.items[1].number <= INT32_MAX &&
      layer.items[0].number + count <= layer.items[1].number;
}
bool validLayer(const Value& layer) {
  return layer.kind == PEACH_SERVICE_ARRAY && layer.items.size() == 2 && nonnegative(layer.items[0]) &&
      integer(layer.items[1]) && layer.items[1].number >= 2 && layer.items[1].number <= 2048 &&
      layer.items[0].number < layer.items[1].number;
}
bool privateMipRange(const Value& v) {
  const auto& levels = v.get("mipLevelCount");
  if (!v.has("mipLevelCount")) return !v.has("mipLevel");
  const auto& level = v.get("mipLevel");
  return positive(levels) && levels.number <= 32 &&
      std::ldexp(1.0, int(levels.number) - 1) <= std::max(v.get("width").number, v.get("height").number) &&
      !oneOf(v.get("format"), {"depth16unorm", "depth32float", "depth32float-stencil8", "stencil8"}) &&
      (!v.has("mipLevel") || (nonnegative(level) && level.number < levels.number)) &&
      (!v.has("storageWrite") || v.has("mipLevel"));
}
double mipDimension(const Value& texture, const char* key) {
  return std::max(1.0, std::floor(std::ldexp(texture.get(key).number, -int(texture.get("mipLevel").number))));
}
bool texture(const Value& v, double limit, bool registration = false) {
  if (!indexedBytes(v) || !positive(v.get("width")) || !positive(v.get("height"))) return false;
  const auto& bytes = v.get("bytes").text;
  const auto& format = v.get("format");
  const auto& layers = v.get("arrayLength");
  const auto& levels = v.get("mipLevelCount");
  const bool volume = v.has("depth");
  if (volume && (!positive(v.get("depth")) || v.has("arrayLength") || v.has("cube") || v.has("generateMipmaps"))) return false;
  const bool layered = v.has("arrayLength") || v.has("cube");
  if ((volume || layered) && (v.has("attachment") || (v.has("storageWrite") && (v.has("cube") || !v.has("privateTexture"))))) return false;
  if (v.has("depthLayer") && !v.has("privateTexture")) return false;
  if (v.has("arrayLength") && !positive(layers)) return false;
  if (v.has("cube") && (!isTrue(v.get("cube")) || v.get("width").number != v.get("height").number)) return false;
  if (v.has("storageWrite") && (!isTrue(v.get("storageWrite")) ||
      !colorFormat(format) || format.text == "rgba8unorm-srgb")) return false;
  if (v.has("srgbView") && (!v.has("privateTexture") || !isTrue(v.get("srgbView")) ||
      v.has("storageWrite") || format.text != "rgba8unorm")) return false;
  if (v.has("privateTexture"))
    return positive(v.get("privateTexture")) && (!volume || (colorFormat(format) && !v.has("mipLevelCount"))) && !v.has("attachment") && privateMipRange(v) &&
        (colorFormat(format) || oneOf(format, {"depth16unorm", "depth32float", "depth32float-stencil8"})) &&
        validDepthLayer(v, (v.has("cube") ? 6 : 1) * (v.has("arrayLength") ? layers.number : 1)) && bytes.empty();
  if (v.has("mipLevel") || (v.has("mipLevelCount") &&
      (v.has("attachment") || v.has("storageWrite") || !positive(levels) || levels.number > 32))) return false;
  double width = v.get("width").number, height = v.get("height").number;
  double depth = volume ? v.get("depth").number : 1;
  const auto layout = metalTexelLayout(format.text);
  if (layout.compressed() && (!text(format) || volume || layered)) return false;
  const auto levelBytes = [&] {
    return std::ceil(width / layout.width) * std::ceil(height / layout.height) * depth * layout.bytes;
  };
  double size = levelBytes();
  for (int level = 1; level < levels.number; ++level) {
    if (width == 1 && height == 1 && depth == 1) return false;
    width = std::max(1.0, std::floor(width / 2));
    height = std::max(1.0, std::floor(height / 2));
    depth = std::max(1.0, std::floor(depth / 2));
    size += levelBytes();
  }
  const double slices = (v.has("cube") ? 6 : 1) * (v.has("arrayLength") ? layers.number : 1);
  size *= slices;
  if (v.has("generateMipmaps"))
    return registration && isTrue(v.get("generateMipmaps")) && levels.number > 1 &&
        !v.has("cube") && !v.has("arrayLength") && oneOf(format, {"rgba8unorm", "bgra8unorm-srgb", "rgba8unorm-srgb"}) &&
        size <= limit && bytes.size() == base64Length(v.get("width").number * v.get("height").number * 4);
  if (v.has("storageWrite"))
    return nonnegative(v.get("attachment")) && size <= limit &&
        (bytes.empty() || bytes.size() == base64Length(size));
  if (v.has("format") && !layout.compressed() && !planeColorFormat(format) &&
      !oneOf(format, {"a8unorm", "abgr4unorm", "rgb9e5ufloat", "bgra8unorm-srgb", "rgba8unorm-srgb"})) return false;
  return size <= limit && (v.has("attachment")
      ? !v.has("format") && nonnegative(v.get("attachment")) && bytes.empty()
      : bytes.size() == base64Length(size));
}
bool sampler(const Value& v) {
  const auto& index = v.get("index");
  const auto& anisotropy = v.get("maxAnisotropy");
  if (anisotropy.defined() && (!integer(anisotropy) || anisotropy.number < 1 || anisotropy.number > 16)) return false;
  const auto& minLod = v.get("lodMinClamp");
  const auto& maxLod = v.get("lodMaxClamp");
  const auto lower = minLod.defined() ? minLod.number : 0;
  const auto upper = maxLod.defined() ? maxLod.number : 32;
  const auto& axes = v.get("borderAxes");
  const auto& color = v.get("borderColor");
  if (axes.defined() && (!positive(axes) || axes.number > 7)) return false;
  if (color.defined() && (!axes.defined() || !nonnegative(color) || color.number > 2)) return false;
  const bool pixel = v.has("pixel");
  if (pixel && !isTrue(v.get("pixel"))) return false;
  bool specialize = pixel || axes.defined();
  unsigned bit = 1;
  for (auto name : {"addressU", "addressV", "addressW"}) {
    const auto& mode = v.get(name);
    if (bit == 4 && !mode.defined()) break;
    if (!oneOf(mode, {"clamp-to-edge", "repeat", "mirror-repeat", "mirror-clamp-to-edge"})) return false;
    if ((pixel || (static_cast<unsigned>(axes.number) & bit)) && mode.text != "clamp-to-edge") return false;
    specialize |= mode.text == "mirror-clamp-to-edge";
    bit <<= 1;
  }
  if (specialize && (index.number >= 16 || upper != 0 || anisotropy.number > 1 || v.get("compare").number != 0 ||
      v.get("minFilter").text != v.get("magFilter").text)) return false;
  return object(v) && integer(index) && index.number >= 0 && index.number < 31 &&
      oneOf(v.get("minFilter"), {"nearest", "linear"}) && oneOf(v.get("magFilter"), {"nearest", "linear"}) &&
      (!v.has("compare") || (nonnegative(v.get("compare")) && v.get("compare").number <= 7)) &&
      (!v.has("mipmapFilter") || oneOf(v.get("mipmapFilter"), {"nearest", "linear"})) &&
      (!minLod.defined() || number(minLod)) && (!maxLod.defined() || number(maxLod)) &&
      lower >= 0 && lower <= upper && upper <= std::numeric_limits<float>::max();
}
bool unique(const Value& v, double limit = kMetalTextureSlots) {
  std::bitset<kMetalBufferBindings> slots;
  for (const auto& item : v.items) {
    const auto& indexValue = item.get("index");
    if (!nonnegative(indexValue) || indexValue.number >= limit) return false;
    const auto slot = static_cast<size_t>(indexValue.number);
    if (slots.test(slot)) return false;
    slots.set(slot);
  }
  return true;
}
double bytes(const Value& v) {
  double total = 0;
  for (auto key : {"buffers", "textures"}) for (const auto& item : v.get(key).items) total += item.get("bytes").text.size();
  return total;
}
bool bindings(const Value& v, double limit, size_t renderTextures = 0) {
  if (!object(v)) return false;
  const auto& buffers = v.get("buffers");
  const auto& textures = v.get("textures");
  const auto& samplers = v.get("samplers");
  if (buffers.kind != PEACH_SERVICE_ARRAY || textures.kind != PEACH_SERVICE_ARRAY || samplers.kind != PEACH_SERVICE_ARRAY || buffers.items.size() > kMetalBufferBindings || textures.items.size() > kMetalTextureSlots || samplers.items.size() > 31) return false;
  for (const auto& item : buffers.items) {
    if (item.has("renderBuffer")) {
      const auto& index = item.get("index");
      const auto& id = item.get("renderBuffer");
      const auto& offset = item.get("offset");
      if (!nonnegative(index) || index.number >= (item.has("size") ? kMetalBufferBindings : 31) ||
          (item.has("size") && !positive(item.get("size"))) || !nonnegative(id) || id.number > 65535 ||
          !nonnegative(offset) || offset.number >= kMaxMetalResourceBytes || item.has("bytes"))
        return false;
    } else if (!resource(item) || item.get("bytes").text.empty()) return false;
  }
  for (const auto& item : textures.items) {
    const bool swizzled = item.has("swizzle");
    if (swizzled) {
      const auto& channels = item.get("swizzle");
      if (!text(channels) || channels.text.size() != 4 || channels.text.find_first_not_of("rgba01") != std::string::npos ||
          item.has("storageWrite") || oneOf(item.get("format"), {"depth16unorm", "depth32float", "depth32float-stencil8"})) return false;
    }
    if (item.has("renderTexture")) {
      const auto& id = item.get("renderTexture");
      const auto& index = item.get("index");
      if (!nonnegative(index) || index.number >= kMetalTextureSlots || !nonnegative(id) ||
          id.number >= renderTextures || item.keys.size() != (swizzled ? 3u : 2u)) return false;
    } else if (!texture(item, limit) || item.get("index").number >= kMetalTextureSlots) return false;
  }
  for (const auto& item : samplers.items) if (!sampler(item)) return false;
  return unique(buffers, kMetalBufferBindings) && unique(textures) && unique(samplers) && bytes(v) <= std::ceil(limit / 3) * 4;
}
bool dimensions(const Value& v) { return v.kind == PEACH_SERVICE_ARRAY && v.items.size() == 3 && std::all_of(v.items.begin(), v.items.end(), positive); }
bool tuple(const Value& value, size_t size) {
  return value.kind == PEACH_SERVICE_ARRAY && value.items.size() == size;
}
bool boundedInteger(const Value& value, double min, double max) {
  return integer(value) && value.number >= min && value.number <= max;
}
bool blend(const Value& value, bool allowDualSource = false) {
  if (!tuple(value, 2)) return false;
  const double maxFactor = allowDualSource ? 18 : 14;
  for (const auto& channel : value.items)
    if (!tuple(channel, 3) || !boundedInteger(channel.items[0], 0, 4) ||
        !boundedInteger(channel.items[1], 0, maxFactor) || !boundedInteger(channel.items[2], 0, maxFactor)) return false;
  return true;
}
bool vertexLayouts(const Value& layouts) {
  if (layouts.kind != PEACH_SERVICE_ARRAY || layouts.items.size() > 31) return false;
  uint32_t locations = 0;
  for (const auto& layout : layouts.items) {
    const auto& attributes = layout.get("attributes");
    if (!object(layout) || !boundedInteger(layout.get("index"), 0, 30) ||
        !boundedInteger(layout.get("stride"), 0, INT32_MAX) ||
        layout.get("perInstance").kind != PEACH_SERVICE_BOOLEAN ||
        attributes.kind != PEACH_SERVICE_ARRAY || attributes.items.empty() || attributes.items.size() > 31)
      return false;
    for (const auto& attribute : attributes.items) {
      if (!object(attribute) || !boundedInteger(attribute.get("index"), 0, 30) ||
          !boundedInteger(attribute.get("format"), 1, 55) ||
          !boundedInteger(attribute.get("offset"), 0, INT32_MAX))
        return false;
      const auto bit = uint32_t{1} << static_cast<unsigned>(attribute.get("index").number);
      if (locations & bit) return false;
      locations |= bit;
    }
  }
  return unique(layouts);
}
bool depthStencilFormat(const Value& v) {
  return oneOf(v, {"depth16unorm", "depth32float", "depth32float-stencil8", "stencil8"});
}
std::string_view pipelineDepthFormat(const Value& v) {
  if (v.has("depthStencilFormat")) return v.get("depthStencilFormat").text;
  return v.has("depth32float") ? "depth32float" : "";
}
bool stencilFace(const Value& v) {
  return tuple(v, 4) && std::all_of(v.items.begin(), v.items.end(), [](const Value& component) {
    return boundedInteger(component, 0, 7);
  });
}
bool stencilState(const Value& v) {
  return object(v) && stencilFace(v.get("front")) && stencilFace(v.get("back")) &&
      boundedInteger(v.get("readMask"), 0, UINT32_MAX) &&
      boundedInteger(v.get("writeMask"), 0, UINT32_MAX);
}
bool colorTarget(const Value& v, bool allowDualSource = false) {
  return v.kind == PEACH_SERVICE_OBJECT &&
      (!v.has("colorFormat") || colorFormat(v.get("colorFormat"))) &&
      (!v.has("colorWriteMask") || boundedInteger(v.get("colorWriteMask"), 0, 15)) &&
      (!v.has("blend") || (!integerColorFormat(v.get("colorFormat")) && blend(v.get("blend"), allowDualSource)));
}
bool validColorSlots(const Value& v) {
  const auto& colors = v.get("additionalColors");
  if (v.has("additionalColors") && (colors.kind != PEACH_SERVICE_ARRAY ||
      colors.items.empty() || colors.items.size() >= 8)) return false;
  if (!v.has("colorSlots")) return true;
  const auto& slots = v.get("colorSlots");
  if (v.has("depthOnly") || slots.kind != PEACH_SERVICE_ARRAY ||
      slots.items.size() != colors.items.size() + 1) return false;
  int first = 0;
  for (const auto& slot : slots.items) {
    if (!boundedInteger(slot, first, 7)) return false;
    first = static_cast<int>(slot.number) + 1;
  }
  return true;
}
bool depthOnly(const Value& v) {
  return isTrue(v.get("depthOnly")) && !v.has("additionalColors") &&
      !v.has("colorFormat") && !v.has("colorWriteMask") && !v.has("blend");
}
bool pipeline(const Value& v) {
  return object(v) && boundedInteger(v.get("id"), 1, INT32_MAX) &&
      (!v.has("fragmentLibraryId") || boundedInteger(v.get("fragmentLibraryId"), 1, INT32_MAX)) &&
      (!v.has("vertexLayouts") || vertexLayouts(v.get("vertexLayouts"))) &&
      text(v.get("vertex")) && !v.get("vertex").text.empty() &&
      (!v.has("depthOnly") || (depthOnly(v) && !pipelineDepthFormat(v).empty())) &&
      (v.has("fragment")
        ? text(v.get("fragment")) && !v.get("fragment").text.empty()
        : !pipelineDepthFormat(v).empty() && !v.has("fragmentLibraryId") && !v.has("fragmentConstants")) &&
      validColorSlots(v) &&
      colorTarget(v, !v.has("additionalColors") && (!v.has("colorSlots") || v.get("colorSlots").items[0].number == 0)) &&
      std::all_of(v.get("additionalColors").items.begin(), v.get("additionalColors").items.end(),
                  [](const Value& target) { return colorTarget(target, false); }) &&
      (!v.has("samples") || boundedInteger(v.get("samples"), 4, 4)) &&
      (!v.has("alphaToCoverage") || (isTrue(v.get("alphaToCoverage")) && v.has("samples") && !v.has("depthOnly"))) &&
      (!v.has("depth32float") || (!v.has("depthStencilFormat") && isTrue(v.get("depth32float")))) &&
      (!v.has("depthStencilFormat") || depthStencilFormat(v.get("depthStencilFormat")));
}
bool scissorRect(const Value& v, double width, double height) {
  if (!tuple(v, 4) || !std::all_of(v.items.begin(), v.items.end(), nonnegative)) return false;
  return v.items[0].number + v.items[2].number <= width &&
         v.items[1].number + v.items[3].number <= height;
}
bool viewport(const Value& v) {
  if (!tuple(v, 6)) return false;
  for (const auto& item : v.items)
    if (!number(item) || !std::isfinite(static_cast<float>(item.number))) return false;
  return v.items[2].number >= 0 && v.items[3].number >= 0 && v.items[4].number <= v.items[5].number &&
      std::isfinite(static_cast<float>(v.items[5].number - v.items[4].number));
}
bool indirectArgs(const Value& v, double minBytes) {
  return object(v) && boundedInteger(v.get("renderBuffer"), 0, 65535) &&
      boundedInteger(v.get("offset"), 0, kMaxMetalResourceBytes - minBytes) &&
      static_cast<uint64_t>(v.get("offset").number) % 4 == 0;
}
bool indices(const Value& v, double count, bool point, bool indirect = false) {
  if (!object(v) || !oneOf(v.get("format"), {"uint16", "uint32"})) return false;
  const int width = v.get("format").text == "uint16" ? 2 : 4;
  if (indirect) {
    const auto& offset = v.get("offset");
    return !point && !v.has("bytes") && !v.has("baseVertex") && !v.has("baseInstance") &&
        boundedInteger(v.get("renderBuffer"), 0, 65535) &&
        boundedInteger(offset, 0, kMaxMetalResourceBytes) &&
        static_cast<uint64_t>(offset.number) % width == 0;
  }
  if (!boundedInteger(v.get("baseVertex"), INT32_MIN, INT32_MAX) ||
      !boundedInteger(v.get("baseInstance"), 0, UINT32_MAX)) return false;
  if (v.has("renderBuffer")) {
    const auto& offset = v.get("offset");
    return !point && !v.has("bytes") && boundedInteger(v.get("renderBuffer"), 0, 65535) &&
        nonnegative(offset) && offset.number + count * width <= kMaxMetalResourceBytes &&
        static_cast<int>(offset.number) % width == 0;
  }
  return !v.has("offset") && base64(v.get("bytes")) && decodedLength(v.get("bytes").text) == count * width;
}
bool draw(const Value& v, double limit, size_t renderTextures) {
  if (!object(v) || !bindings(v.get("vertex"), limit, renderTextures) ||
      !bindings(v.get("fragment"), limit, renderTextures)) return false;
  for (const auto& t : v.get("vertex").get("textures").items)
    if (t.has("storageWrite")) return false;
  const bool indirect = v.has("indirect");
  const bool indexed = v.has("indices");
  const auto& topology = v.get("topology");
  if (indirect) {
    if (!indirectArgs(v.get("indirect"), indexed ? 20 : 16) ||
        v.has("start") || v.has("count") || v.has("instances") || v.has("firstInstance") ||
        topology.text == "point" ||
        (indexed && !indices(v.get("indices"), 0, false, true))) return false;
  } else {
    if (!boundedInteger(v.get("start"), 0, UINT32_MAX) ||
        !boundedInteger(v.get("count"), 1, UINT32_MAX) ||
        !boundedInteger(v.get("instances"), 1, UINT32_MAX) ||
        (indexed && (v.get("start").number || !indices(v.get("indices"), v.get("count").number, topology.text == "point"))) ||
        (v.has("firstInstance") && (indexed || !boundedInteger(v.get("firstInstance"), 0, UINT32_MAX)))) return false;
  }
  const auto& raster = v.get("rasterization");
  const auto& depth = v.get("depth");
  const auto& bias = v.get("depthBias");
  const auto& color = v.get("blendColor");
  return (!v.has("pipeline") || pipeline(v.get("pipeline"))) &&
      (!v.has("topology") || oneOf(topology, {"triangle-strip", "line", "line-strip"}) ||
        (!indirect && oneOf(topology, {"point"}) &&
         v.get("count").number * v.get("instances").number <= UINT32_MAX)) &&
      (!v.has("viewport") || viewport(v.get("viewport"))) &&
      (!v.has("rasterization") || (object(raster) && oneOf(raster.get("frontFace"), {"cw", "ccw"}) &&
        oneOf(raster.get("cullMode"), {"none", "front", "back"}) &&
        (!raster.has("unclippedDepth") || isTrue(raster.get("unclippedDepth"))))) &&
      (!v.has("stencil") || stencilState(v.get("stencil"))) &&
      (!v.has("stencilReference") || boundedInteger(v.get("stencilReference"), 0, UINT32_MAX)) &&
      (!v.has("blendColor") || (tuple(color, 4) && std::all_of(color.items.begin(), color.items.end(), number))) &&
      (!v.has("depthBias") || (tuple(bias, 3) && boundedInteger(bias[0], INT32_MIN, INT32_MAX) &&
        number(bias[1]) && std::abs(bias[1].number) <= std::numeric_limits<float>::max() &&
        number(bias[2]) && std::abs(bias[2].number) <= std::numeric_limits<float>::max())) &&
      (!v.has("depth") || (tuple(depth, 2) && boundedInteger(depth.items[0], 0, 7) &&
        depth.items[1].kind == PEACH_SERVICE_BOOLEAN)) &&
      (!v.has("visibilityOffset") || (boundedInteger(v.get("visibilityOffset"), 0, kMaxMetalResourceBytes - 8) &&
        static_cast<uint64_t>(v.get("visibilityOffset").number) % 8 == 0));
}
double renderBytes(const Value& v) {
  double total = v.get("bytes").text.size();
  for (const auto& color : v.get("additionalColors").items) total += color.get("bytes").text.size();
  for (const auto& item : v.get("draws").items)
    total += bytes(item.get("vertex")) + bytes(item.get("fragment")) + item.get("indices").get("bytes").text.size();
  return total;
}
bool renderPass(const Value& v, double limit, size_t renderTextures) {
  const auto& p = v.get("pipeline");
  const auto& colors = v.get("additionalColors");
  const auto& depth = v.get("clearDepth");
  const auto& draws = v.get("draws");
  const auto format = colorFormatOr(v);
  const auto width = v.get("width").number, height = v.get("height").number;
  const bool hasDepth = v.has("clearDepth");
  const std::string_view depthFormat = v.has("depthStencilFormat")
      ? std::string_view(v.get("depthStencilFormat").text) : hasDepth ? "depth32float" : "";
  const bool hasStencil = depthFormat == "depth32float-stencil8" || depthFormat == "stencil8";
  if (hasDepth != (!depthFormat.empty() && depthFormat != "stencil8")) return false;
  if (!hasDepth && (v.has("loadDepth") || v.has("storeDepth"))) return false;
  if (v.has("depthLayer") && (!v.has("privateDepthTexture") || v.has("samples") || hasStencil || !validDepthLayer(v))) return false;
  if (v.has("privateDepthTexture") &&
      (depthFormat.empty() || !boundedInteger(v.get("privateDepthTexture"), 1, INT32_MAX)))
    return false;
  const auto& resolveDepth = v.get("resolveDepthTexture");
  if (v.has("resolveDepthTexture") && (!hasDepth || !v.has("samples") || v.has("depthLayer") ||
      !boundedInteger(resolveDepth, 1, INT32_MAX) || resolveDepth.same(v.get("privateDepthTexture")) ||
      resolveDepth.same(v.get("privateTexture")) || resolveDepth.same(v.get("privateMultisampleTexture")))) return false;
  if (v.has("depthResolveFilter") &&
      (!v.has("resolveDepthTexture") || !oneOf(v.get("depthResolveFilter"), {"sample0", "min", "max"}))) return false;
  for (const auto* key : {"loadDepth", "storeDepth", "loadStencil", "storeStencil"})
    if (v.has(key) && (!v.has("privateDepthTexture") || v.get(key).kind != PEACH_SERVICE_BOOLEAN))
      return false;
  if (!hasStencil && (v.has("loadStencil") || v.has("storeStencil"))) return false;
  if (v.has("depthOnly") && (!depthOnly(v) || depthFormat.empty() || v.has("attachment") || v.has("discardColor") ||
      v.has("privateTexture") || v.has("privateMultisampleTexture") || v.has("loadMultisample") ||
      v.has("storeMultisample") || v.has("colorMip") || v.has("bytes") || v.has("clear") || v.has("load"))) return false;
  if (!validColorSlots(v)) return false;
  double sharedBytes = 0;
  for (size_t i = 0; i <= colors.items.size() && !v.has("depthOnly"); ++i) {
    const auto& color = i ? colors.items[i - 1] : v;
    const auto& clear = color.get("clear");
    const bool msaaOnly = v.has("samples") && color.has("privateMultisampleTexture") &&
        !color.has("privateTexture") && !color.has("attachment") && color.get("bytes").text.empty();
    if (!base64(color.get("bytes")) || (color.has("colorFormat") && !colorFormat(color.get("colorFormat"))) ||
        ((i || color.has("attachment")) && !msaaOnly && !boundedInteger(color.get("attachment"), 0, INT32_MAX)) ||
        (color.has("discardColor") && (v.has("samples") || !isTrue(color.get("discardColor")))) ||
        (!oneOf(color.get("load"), {"clear"}) && (v.has("samples") || !oneOf(color.get("load"), {"load"}))) ||
        !tuple(clear, 4) || !std::all_of(clear.items.begin(), clear.items.end(), number)) return false;
    if (color.has("privateMultisampleTexture")) {
      const auto& ms = color.get("privateMultisampleTexture");
      if (!v.has("samples") || !boundedInteger(ms, 1, INT32_MAX) ||
          ms.same(color.get("privateTexture")) || ms.same(v.get("privateDepthTexture")) ||
          ms.same(resolveDepth)) return false;
    }
    for (const auto* key : {"loadMultisample", "storeMultisample"})
      if (color.has(key) && (!color.has("privateMultisampleTexture") || color.get(key).kind != PEACH_SERVICE_BOOLEAN))
        return false;
    if (color.has("colorMip")) {
      const auto& mip = color.get("colorMip");
      if (!color.has("privateTexture") || v.has("samples") || !object(mip) ||
          !boundedInteger(mip.get("width"), 1, INT32_MAX) || !boundedInteger(mip.get("height"), 1, INT32_MAX) ||
          !mip.has("mipLevel") || !privateMipRange(mip) ||
          (mip.has("layer") && !validLayer(mip.get("layer"))) ||
          mipDimension(mip, "width") != width || mipDimension(mip, "height") != height) return false;
    }
    if (color.has("privateTexture")) {
      if (!boundedInteger(color.get("privateTexture"), 1, INT32_MAX) || !color.get("bytes").text.empty() ||
          color.get("privateTexture").same(resolveDepth) ||
          color.get("privateTexture").same(v.get("privateDepthTexture"))) return false;
    } else if (!msaaOnly) {
      sharedBytes += width * height * texelSize(colorFormatOr(color));
    }
    for (size_t j = 0; j < i; ++j) {
      const auto& other = j ? colors.items[j - 1] : v;
      if ((color.has("attachment") && other.has("attachment") &&
           color.get("attachment").number == other.get("attachment").number) ||
          (color.has("privateTexture") && color.get("privateTexture").same(other.get("privateTexture"))) ||
          (color.has("privateMultisampleTexture") &&
           (color.get("privateMultisampleTexture").same(other.get("privateMultisampleTexture")) ||
            color.get("privateMultisampleTexture").same(other.get("privateTexture")))) ||
          (other.has("privateMultisampleTexture") && color.has("privateTexture") &&
           color.get("privateTexture").same(other.get("privateMultisampleTexture")))) return false;
    }
  }
  const auto matches = [&](const Value& p) {
    const auto& targets = p.get("additionalColors");
    if (p.has("depthOnly") != v.has("depthOnly") || targets.items.size() != colors.items.size() ||
        !p.get("colorSlots").same(v.get("colorSlots"))) return false;
    for (size_t i = 0; i < colors.items.size(); ++i)
      if (colorFormatOr(targets.items[i]) != colorFormatOr(colors.items[i])) return false;
    return colorFormatOr(p) == format && p.get("samples").same(v.get("samples")) &&
        pipelineDepthFormat(p) == depthFormat;
  };
  if (!object(v) || !oneOf(v.get("type"), {"render"}) || sharedBytes > limit ||
      (p.kind != PEACH_SERVICE_NULL && (!pipeline(p) || !matches(p))) ||
      !positive(v.get("width")) || !positive(v.get("height")) ||
      (v.has("samples") && !boundedInteger(v.get("samples"), 4, 4)) ||
      (v.has("depthStencilFormat") && !depthStencilFormat(v.get("depthStencilFormat"))) ||
      (hasDepth && (!number(depth) || depth.number < 0 || depth.number > 1)) ||
      (v.has("clearStencil") && (!hasStencil || !boundedInteger(v.get("clearStencil"), 0, UINT32_MAX))) ||
      (v.has("visibilityBuffer") && !boundedInteger(v.get("visibilityBuffer"), 0, 65535)) ||
      draws.kind != PEACH_SERVICE_ARRAY || draws.items.size() > 65536 ||
      (p.kind == PEACH_SERVICE_NULL && !draws.items.empty())) return false;
  for (const auto& item : draws.items) {
    if (hole(item)) continue;
    if (!draw(item, limit, renderTextures) ||
        (item.has("scissor") && !scissorRect(item.get("scissor"), width, height)) ||
        ((item.has("depth") || item.has("depthBias")) && !hasDepth) ||
        ((item.has("stencil") || item.has("stencilReference")) && !hasStencil) ||
        (item.has("visibilityOffset") && !v.has("visibilityBuffer")) ||
        (item.has("pipeline") && !matches(item.get("pipeline")))) return false;
    for (const auto& tex : item.get("fragment").get("textures").items) {
      if (!tex.has("storageWrite")) continue;
      if (tex.has("privateTexture")) {
        const auto& id = tex.get("privateTexture");
        if (id.same(v.get("privateDepthTexture")) || id.same(resolveDepth)) return false;
        for (size_t i = 0; i <= colors.items.size() && !v.has("depthOnly"); ++i) {
          const auto& color = i ? colors.items[i - 1] : v;
          if (id.same(color.get("privateTexture")) || id.same(color.get("privateMultisampleTexture"))) return false;
        }
      } else if (tex.has("attachment")) {
        for (size_t i = 0; i <= colors.items.size() && !v.has("depthOnly"); ++i) {
          const auto& color = i ? colors.items[i - 1] : v;
          if (tex.get("attachment").number == color.get("attachment").number) return false;
        }
      }
    }
  }
  return true;
}
bool validAspect(const Value& format, const Value& aspect) {
  if (oneOf(aspect, {"depth-only"})) return oneOf(format, {"depth16unorm", "depth32float", "depth32float-stencil8"});
  if (oneOf(aspect, {"stencil-only"})) return oneOf(format, {"stencil8", "depth32float-stencil8"});
  return false;
}
bool privateTexture(const Value& v, bool region = false) {
  if (v.has("depthLayer") && (!region || !validDepthLayer(v))) return false;
  if (v.has("depth")) {
    const auto& depth = v.get("depth");
    if (!region || !colorFormat(v.get("format")) || v.has("mipLevelCount") ||
        (v.has("depthLayer") ? !v.get("depthLayer").items[1].same(depth) : !boundedInteger(depth, 1, 1))) return false;
  }
  return object(v) && positive(v.get("id")) && positive(v.get("width")) &&
      positive(v.get("height")) &&
      (colorFormat(v.get("format")) || (region && depthStencilFormat(v.get("format"))));
}
double textureBytes(const Value& texture) {
  return base64Length(texture.get("width").number * texture.get("height").number *
      texelSize(texture.get("format").text));
}
bool renderTexture(const Value& v, bool transfer = false) {
  if (v.has("mipLevel") || v.has("mipLevelCount") || v.has("depthLayer") || v.has("depth"))
    return transfer && privateTexture(v, transfer) && privateMipRange(v);
  return privateTexture(v, transfer) || (object(v) && !v.has("id") && positive(v.get("width")) &&
      positive(v.get("height")) && colorFormat(v.get("format")) && base64(v.get("bytes")) &&
      v.get("bytes").text.size() <= base64Length(kMaxMetalResourceBytes) &&
      (!v.has("attachment") || nonnegative(v.get("attachment"))));
}
bool blitRegion(const Value& texture, const Value& origin, const Value& size) {
  return (size.items.size() == 2 || (texture.has("depth") && validDepthLayer(texture, size.items[2].number))) &&
      tuple(origin, 2) && nonnegative(origin.items[0]) && nonnegative(origin.items[1]) &&
      origin.items[0].number + size.items[0].number <= mipDimension(texture, "width") &&
      origin.items[1].number + size.items[1].number <= mipDimension(texture, "height");
}
bool imageFilterStage(const Value& v) {
  const auto& source = v.get("source");
  const auto& dest = v.get("destination");
  const auto& filter = v.get("filter");
  if (v.get("clamp").kind != PEACH_SERVICE_BOOLEAN || !object(filter)) return false;
  if (oneOf(filter.get("kind"), {"gaussian"}))
    return number(filter.get("sigma")) && filter.get("sigma").number >= 0 &&
        source.get("width").same(dest.get("width")) && source.get("height").same(dest.get("height"));
  const auto pair = [](const Value& value) {
    return tuple(value, 2) && number(value.items[0]) && number(value.items[1]);
  };
  return oneOf(filter.get("kind"), {"lanczos", "bilinear"}) && pair(filter.get("scale")) &&
      filter.get("scale").items[0].number > 0 && filter.get("scale").items[1].number > 0 &&
      pair(filter.get("translation"));
}
bool computeStage(const Value& v, double limit, size_t renderTextures = 0, bool allowIndirect = false) {
  const bool indirect = v.has("indirect");
  return positive(v.get("id")) && text(v.get("function")) && !v.get("function").text.empty() &&
      bindings(v, limit, renderTextures) && dimensions(v.get("threadgroup")) &&
      (indirect ? (allowIndirect && !v.has("threads") && indirectArgs(v.get("indirect"), 12))
                : dimensions(v.get("threads")));
}
bool renderStages(const Value& v, bool sequence, double limit, size_t renderTextures, double payload) {
  if (v.kind != PEACH_SERVICE_ARRAY || v.items.size() < (sequence ? 1 : 2) ||
      v.items.size() > 65536) return false;
  struct Attachment {
    double width, height;
    std::string format;
    double privateId;
    const Value* directWriter = nullptr;
  };
  std::map<double, Attachment> attachments;
  double readback = 0;
  const double budget = base64Length(limit);
  bool hasStandaloneStage = false;
  for (const auto& stage : v.items) {
    const bool blit = oneOf(stage.get("type"), {"blit"});
    const bool copyToBuffer = oneOf(stage.get("type"), {"textureReadback"});
    const bool filter = oneOf(stage.get("type"), {"imageFilter"});
    if (sequence && oneOf(stage.get("type"), {"compute"})) {
      if (!computeStage(stage, limit, renderTextures, true)) return false;
      hasStandaloneStage = true;
      const auto& textures = stage.get("textures").items;
      for (const auto& texture : textures) {
        if (!texture.has("storageWrite") || !texture.has("attachment")) continue;
        const auto id = texture.get("attachment").number;
        const auto& format = texture.get("format").text;
        const auto size = texture.get("bytes").text.size();
        const auto prior = attachments.find(id);
        if (prior != attachments.end()) {
          if (prior->second.format != format || size) return false;
        } else {
          if (!size) return false;
          readback += size;
          attachments.emplace(id, Attachment{texture.get("width").number,
              texture.get("height").number, format, 0});
        }
      }
      for (const auto& texture : textures) {
        if (!texture.has("attachment")) continue;
        const auto prior = attachments.find(texture.get("attachment").number);
        if (prior == attachments.end() || prior->second.privateId ||
            prior->second.width != texture.get("width").number ||
            prior->second.height != texture.get("height").number) return false;
      }
      payload += bytes(stage);
    } else if (sequence && oneOf(stage.get("type"), {"bufferCopy"})) {
      if (!boundedInteger(stage.get("source"), 0, 65535) ||
          !boundedInteger(stage.get("destination"), 0, 65535) ||
          !boundedInteger(stage.get("sourceOffset"), 0, kMaxMetalResourceBytes) ||
          !boundedInteger(stage.get("destinationOffset"), 0, kMaxMetalResourceBytes) ||
          !boundedInteger(stage.get("size"), 1, kMaxMetalResourceBytes)) return false;
      hasStandaloneStage = true;
    } else if (sequence && oneOf(stage.get("type"), {"bufferFill"})) {
      if (!boundedInteger(stage.get("destination"), 0, 65535) ||
          !boundedInteger(stage.get("offset"), 0, kMaxMetalResourceBytes) ||
          !boundedInteger(stage.get("size"), 1, kMaxMetalResourceBytes) ||
          !boundedInteger(stage.get("value"), 0, 255)) return false;
      hasStandaloneStage = true;
    } else if (sequence && oneOf(stage.get("type"), {"generateMipmaps"})) {
      const auto& tex = stage.get("texture");
      if (!privateTexture(tex, true) || !privateMipRange(tex) || tex.has("depth") ||
          !tex.has("mipLevelCount") || tex.get("mipLevelCount").number <= 1 ||
          (tex.has("mipLevel") && tex.get("mipLevel").number != 0) ||
          depthStencilFormat(tex.get("format")) || integerColorFormat(tex.get("format")) ||
          (tex.has("depthLayer") && tex.get("depthLayer").items[0].number != 0)) return false;
      hasStandaloneStage = true;
    } else if (sequence && (blit || copyToBuffer || filter || oneOf(stage.get("type"), {"coreImage"}))) {
      const auto& inputs = stage.get("inputs");
      const auto& dest = stage.get("destination");
      if (!copyToBuffer && !renderTexture(dest, blit)) return false;
      if (blit || copyToBuffer) {
        const auto& source = stage.get("source");
        const auto& size = stage.get("size");
        if (!renderTexture(source, true) || !(tuple(size, 2) || (blit && tuple(size, 3) && positive(size.items[2]))) ||
            !positive(size.items[0]) || !positive(size.items[1]) ||
            !blitRegion(source, stage.get("sourceOrigin"), size)) return false;
        if (blit && source.has("id") && source.get("id").same(dest.get("id"))) {
          const auto& sourceLayer = source.get("depthLayer");
          const auto& destLayer = dest.get("depthLayer");
          if (!source.get("depth").same(dest.get("depth")) || !sourceLayer[1].same(destLayer[1]) ||
              (source.get("mipLevel").number == dest.get("mipLevel").number &&
               (source.has("depth") || sourceLayer[0].number == destLayer[0].number))) return false;
        }
        if (blit && (source.get("format").text != dest.get("format").text ||
            (source.has("attachment") && dest.has("attachment") &&
             source.get("attachment").same(dest.get("attachment"))) ||
            !blitRegion(dest, stage.get("destinationOrigin"), size) ||
            (depthStencilFormat(source.get("format")) &&
             (stage.get("sourceOrigin").items[0].number != 0 || stage.get("sourceOrigin").items[1].number != 0 ||
              stage.get("destinationOrigin").items[0].number != 0 || stage.get("destinationOrigin").items[1].number != 0 ||
              size.items[0].number != source.get("width").number || size.items[1].number != source.get("height").number ||
              size.items[0].number != dest.get("width").number || size.items[1].number != dest.get("height").number)))) return false;
      } else if (filter) {
        if (!renderTexture(stage.get("source")) || !imageFilterStage(stage)) return false;
      } else {
        const auto& operation = stage.get("operation");
        if (!base64(operation) || operation.text.empty() || operation.text.size() > budget ||
            inputs.kind != PEACH_SERVICE_ARRAY || inputs.items.size() > 31) return false;
        payload += operation.text.size();
      }
      hasStandaloneStage = true;
      const auto agrees = [&](const Value& texture, const Attachment& prior) {
        return !prior.privateId && prior.width == texture.get("width").number &&
            prior.height == texture.get("height").number && prior.format == texture.get("format").text &&
            texture.get("bytes").text.empty();
      };
      const auto count = blit || copyToBuffer || filter ? 1 : inputs.items.size();
      for (size_t i = 0; i < count; ++i) {
        const auto& input = blit || copyToBuffer || filter ? stage.get("source") : inputs.items[i];
        if (!blit && !copyToBuffer && !filter && !renderTexture(input)) return false;
        if (input.has("id")) continue;
        if (!input.has("attachment")) {
          const auto size = textureBytes(input);
          if (input.get("bytes").text.size() != size) return false;
          payload += size;
          continue;
        }
        const auto prior = attachments.find(input.get("attachment").number);
        if (prior == attachments.end() || !agrees(input, prior->second)) return false;
      }
      if (copyToBuffer) {
        const auto& index = stage.get("attachment");
        const auto& size = stage.get("size").items;
        const auto& srcFmt = stage.get("source").get("format");
        if (srcFmt.text == "depth32float-stencil8" && !stage.has("aspect")) return false;
        if (stage.has("aspect") && !validAspect(srcFmt, stage.get("aspect"))) return false;
        if (!nonnegative(index) || index.number > 65535 ||
            !attachments.emplace(index.number, Attachment{}).second) return false;
        const auto aspect = stage.has("aspect") ? std::string_view(stage.get("aspect").text) : std::string_view{};
        readback += base64Length(size[0].number * size[1].number * aspectTexelSize(srcFmt.text, aspect));
      } else if (!dest.has("id")) {
        if (!dest.has("attachment")) return false;
        const auto id = dest.get("attachment").number;
        const auto prior = attachments.find(id);
        if (prior != attachments.end()) {
          if (!agrees(dest, prior->second)) return false;
        } else {
          const auto size = textureBytes(dest);
          if (dest.get("bytes").text.size() != size) return false;
          payload += size;
          readback += size;
          attachments.emplace(id, Attachment{dest.get("width").number, dest.get("height").number,
              dest.get("format").text, 0});
        }
      }
    } else {
      const auto isMsaaOnly = [&](const Value& c) {
        return stage.has("samples") && c.has("privateMultisampleTexture") &&
            !c.has("privateTexture") && !c.has("attachment") && c.get("bytes").text.empty();
      };
      if (!renderPass(stage, limit, renderTextures) ||
          (!stage.has("depthOnly") && !stage.has("attachment") && !isMsaaOnly(stage))) return false;
      const auto& colors = stage.get("additionalColors").items;
      // multisample draws can read the resolve target before the pass resolves it.
      const auto* directWriter = stage.has("samples") ? nullptr : &stage;
      for (size_t i = 0; i <= colors.size() && !stage.has("depthOnly"); ++i) {
        const auto& color = i ? colors[i - 1] : stage;
        if (isMsaaOnly(color)) continue;
        const auto id = color.get("attachment").number;
        const Attachment attachment{stage.get("width").number, stage.get("height").number,
            colorFormatOr(color), color.get("privateTexture").number, directWriter};
        const auto prior = attachments.find(id);
        const auto size = color.get("bytes").text.size();
        if (prior != attachments.end()) {
          const auto& old = prior->second;
          if (old.width != attachment.width || old.height != attachment.height ||
              old.format != attachment.format || old.privateId != attachment.privateId || size) return false;
        } else if (!attachment.privateId) {
          const auto expected = base64Length(attachment.width * attachment.height * texelSize(attachment.format));
          if (size != (oneOf(color.get("load"), {"load"}) ? expected : 0)) return false;
          readback += expected;
        }
        attachments.insert_or_assign(id, attachment);
      }
      for (const auto& item : stage.get("draws").items)
        for (const auto key : {"vertex", "fragment"})
          for (const auto& texture : item.get(key).get("textures").items) {
            if (!texture.has("attachment")) continue;
            if (texture.has("storageWrite")) {
              if (!sequence || std::string_view(key) != "fragment") return false;
              const auto id = texture.get("attachment").number;
              const auto& format = texture.get("format").text;
              const auto size = texture.get("bytes").text.size();
              const auto prior = attachments.find(id);
              if (prior != attachments.end()) {
                if (prior->second.directWriter == &stage || prior->second.privateId ||
                    prior->second.format != format || prior->second.width != texture.get("width").number ||
                    prior->second.height != texture.get("height").number || size) return false;
              } else {
                if (!size) return false;
                readback += size;
                attachments.emplace(id, Attachment{texture.get("width").number,
                    texture.get("height").number, format, 0});
              }
              hasStandaloneStage = true;
              continue;
            }
            const auto source = attachments.find(texture.get("attachment").number);
            if (source == attachments.end() ||
                source->second.directWriter == &stage || source->second.privateId ||
                source->second.width != texture.get("width").number ||
                source->second.height != texture.get("height").number) return false;
          }
      payload += renderBytes(stage);
    }
    if (payload > budget || readback > budget) return false;
  }
  return hasStandaloneStage == sequence;
}
bool sourcePath(std::string_view path) {
  if (path.empty() || path.size() >= 1024 || path.find('\0') != std::string_view::npos ||
      path.find('\\') != std::string_view::npos) return false;
  while (!path.empty()) {
    const auto index = path.find('/');
    const auto part = path.substr(0, index);
    if (part.empty() || part == "." || part == "..") return false;
    if (index == std::string_view::npos) return true;
    path.remove_prefix(index + 1);
  }
  return false;
}
bool library(const Value& v) {
  const unsigned variants = v.has("metallib") + v.has("source") + v.has("sources") + v.has("sourceFiles");
  if (variants != 1) return false;
  if (v.has("compileOptions")) {
    const auto& options = v.get("compileOptions");
    const auto& macros = options.get("preprocessorMacros");
    if (!v.has("source") || options.kind != PEACH_SERVICE_OBJECT ||
        !boundedInteger(options.get("languageVersion"), 1, 0x40001) ||
        !boundedInteger(options.get("mathMode"), 0, 2) ||
        !boundedInteger(options.get("mathFloatingPointFunctions"), 0, 1) ||
        (options.has("preserveInvariance") &&
         options.get("preserveInvariance").kind != PEACH_SERVICE_BOOLEAN) ||
        macros.kind != PEACH_SERVICE_OBJECT) return false;
    for (const auto& value : macros.items)
      if (!text(value)) return false;
  }
  if (v.has("metallib")) return compiled(v.get("metallib"), kMaxMetalLibraryBytes);
  const auto source = [](const Value& value) { return boundedInteger(value, 0, kMaxMetalSourceBytes); };
  if (v.has("source")) return source(v.get("source"));
  const auto& files = v.get("sourceFiles");
  const auto& units = v.has("sourceFiles") ? files : v.get("sources");
  if (units.items.empty() || units.items.size() > 128 ||
      units.kind != (v.has("sourceFiles") ? PEACH_SERVICE_OBJECT : PEACH_SERVICE_ARRAY)) return false;
  bool hasMetal = !v.has("sourceFiles");
  for (std::string_view path : units.keys) {
    if (!sourcePath(path)) return false;
    if (path.size() >= 6 && path.substr(path.size() - 6) == ".metal") hasMetal = true;
    else if (path.size() < 2 || path.substr(path.size() - 2) != ".h") return false;
  }
  double total = 0;
  for (const auto& item : units.items) {
    if (!source(item)) return false;
    total += item.number;
  }
  return hasMetal && total <= 8 * 1024 * 1024;
}
bool operation(const Value& v) {
  if (!object(v) || !text(v.get("type"))) return false;
  const auto& type = v.get("type").text;
  constexpr auto limit = kMaxMetalResourceBytes;
  if (type == "registerPrivateTexture") {
    const auto& sample = v.get("sample");
    return !v.has("sample") || (texture(sample, limit, true) && !sample.has("attachment") &&
        !sample.has("privateTexture") && sample.get("index").number == 0);
  }
  if (type == "presentTexture" || type == "releaseLayer") {
    const auto validId = [](const Value& id) { return positive(id) && id.number <= 0x7fffffff; };
    return validId(v.get("id")) && (type == "releaseLayer" ||
        (v.get("opaque").kind == PEACH_SERVICE_BOOLEAN && (!v.has("layer") || validId(v.get("layer")))));
  }
  if (type == "realityFrame" || type == "realityPresent")
    return positive(v.get("view")) && positive(v.get("width")) && positive(v.get("height")) &&
        (type == "realityPresent" ? positive(v.get("id")) : positive(v.get("color")) && positive(v.get("depth")));
  if (type == "registerPrivateBuffer")
    return positive(v.get("length")) && (v.has("bytes")
        ? v.get("length").number <= limit && base64(v.get("bytes")) && bufferLength(v) == v.get("length").number
        : !v.has("zeroFill"));
  if (type == "renderPipeline") return pipeline(v) && (!v.has("reflection") || isTrue(v.get("reflection")));
  if (type == "render" || type == "renderBatch" || type == "renderSequence") {
    double remaining = limit;
    if (v.has("renderBuffers")) {
      const auto& buffers = v.get("renderBuffers");
      if (buffers.kind != PEACH_SERVICE_ARRAY || buffers.items.size() > 65536) return false;
      for (size_t i = 0; i < buffers.items.size(); ++i) {
        const auto& entry = buffers.items[i];
        if (!object(entry) || !nonnegative(entry.get("index")) || entry.get("index").number != i) return false;
        if (entry.has("privateBuffer")) {
          if (!positive(entry.get("privateBuffer")) || entry.has("bytes") || entry.has("zeroFill")) return false;
          continue;
        }
        if (!indexedBytes(entry)) return false;
        remaining -= bufferLength(entry);
      }
      if (remaining < 0) return false;
    }
    const auto& textures = v.get("renderTextures");
    double payload = 0;
    if (v.has("renderTextures")) {
      if (textures.kind != PEACH_SERVICE_ARRAY || textures.items.size() > 65536) return false;
      for (size_t i = 0; i < textures.items.size(); ++i) {
        const auto& entry = textures.items[i];
        if (!object(entry) || !nonnegative(entry.get("index")) || entry.get("index").number != i) return false;
        if (entry.has("sampledTexture")) {
          if (!boundedInteger(entry.get("sampledTexture"), 1, INT32_MAX) ||
              entry.keys.size() != (entry.has("format") ? 3 : 2) ||
              (entry.has("format") && !oneOf(entry.get("format"), {"rgba8unorm-srgb"}))) return false;
          continue;
        }
        if (!texture(entry, remaining) ||
            entry.has("attachment") || entry.has("privateTexture") || entry.has("renderTexture")) return false;
        payload += entry.get("bytes").text.size();
      }
    }
    const auto count = textures.items.size();
    if (type == "render") {
      for (const auto& item : v.get("draws").items)
        for (const auto key : {"vertex", "fragment"})
          for (const auto& tex : item.get(key).get("textures").items)
            if (tex.has("attachment")) return false;
      return renderPass(v, remaining, count) && payload + renderBytes(v) <= base64Length(remaining);
    }
    const bool sequence = type == "renderSequence";
    return renderStages(v.get(sequence ? "stages" : "passes"), sequence, remaining, count, payload);
  }
  if (type == "privateTextureRegion") {
    if (v.has("readMipmaps")) return isTrue(v.get("readMipmaps")) && v.keys.size() == 3 &&
        boundedInteger(v.get("id"), 1, INT32_MAX);
    const auto& region = v.get("region");
    const auto& fmt = v.get("format");
    if (!privateTexture(v, true) || !privateMipRange(v)) return false;
    if (fmt.text == "depth32float-stencil8" && !v.has("aspect")) return false;
    if (v.has("aspect") && !validAspect(fmt, v.get("aspect"))) return false;
    if (!scissorRect(region, mipDimension(v, "width"), mipDimension(v, "height")) ||
        !positive(region.items[2]) || !positive(region.items[3])) return false;
    const auto aspect = v.has("aspect") ? std::string_view(v.get("aspect").text) : std::string_view{};
    const bool stencilUpload = v.has("bytes") && (aspect == "stencil-only" || fmt.text == "stencil8");
    if (stencilUpload && (region.items[0].number != 0 || region.items[1].number != 0 ||
        region.items[2].number != mipDimension(v, "width") || region.items[3].number != mipDimension(v, "height")))
      return false;
    const auto size = region.items[2].number * region.items[3].number * aspectTexelSize(fmt.text, aspect);
    const auto& bytes = v.get("bytes");
    return size <= limit && (!v.has("bytes") || (base64(bytes) && bytes.text.size() == base64Length(size)));
  }
  if (type == "library") return library(v);
  if (type == "release" || type == "wait" || type == "releaseCommand" || type == "releaseTexture" ||
      type == "releaseBuffer")
    return positive(v.get("id"));
  if (!positive(v.get("id")) || !text(v.get("function")) || v.get("function").text.empty()) return false;
  if (type == "pipeline") return !v.has("reflection") || isTrue(v.get("reflection"));
  if (type != "compute" || !computeStage(v, limit)) return false;
  const auto& textures = v.get("textures").items;
  return std::none_of(textures.begin(), textures.end(), [](const Value& texture) {
    return texture.has("attachment");
  });
}
WireResult response(const Value& v) {
  if (!object(v)) return {{}, "Malformed Metal host response"};
  const auto& ok = v.get("ok");
  if (ok.kind == PEACH_SERVICE_BOOLEAN && !ok.truthy() && text(v.get("domain")) && safe(v.get("code")) && text(v.get("error"))) return {record({{"ok", false}, {"domain", v.get("domain")}, {"code", v.get("code")}, {"error", v.get("error")}})};
  if (ok.kind != PEACH_SERVICE_BOOLEAN || !ok.truthy() || !v.has("result")) return {{}, "Malformed Metal host response"};
  const auto& result = v.get("result");
  if (!object(result)) return {{}, "Malformed Metal host result"};
  const auto& kind = result.get("kind");
  if (result.has("colorFormat") && !colorFormat(result.get("colorFormat"))) return {{}, "Malformed Metal render color format"};
  if (oneOf(kind, {"released"})) return {record({{"ok", true}, {"result", record({{"kind", kind}})}})};
  if (oneOf(kind, {"privateTexture", "presented"}) && positive(result.get("id")))
    return {record({{"ok", true}, {"result", record({{"kind", kind}, {"id", result.get("id")}})}})};
  if (result.has("attachmentConfigApplied") && !isTrue(result.get("attachmentConfigApplied")))
    return {{}, "Malformed Metal attachment configuration acknowledgement"};
  const auto functions = [&] {
    return readMetalMetadata(record({
        {"version", 4.0},
        {"shader", record({{"vertexEntry", Value::null()}, {"fragmentEntry", Value::null()},
                           {"computeEntry", Value::null()}})},
        {"functions", result.get("functions")},
        {"bindings", result.has("bindings") ? result.get("bindings") : Value::array()},
    }));
  };
  if (oneOf(kind, {"pipeline"})) {
    auto ready = record({{"kind", kind}});
    if (result.has("functions")) {
      auto metadata = functions();
      if (metadata.failed()) return metadata;
      ready.set("functions", metadata.value.get("functions"));
      if (result.has("bindings")) ready.set("bindings", metadata.value.get("bindings"));
    }
    if (result.has("computeLimits")) {
      const auto& limits = result.get("computeLimits");
      const auto& width = limits.get("threadExecutionWidth");
      const auto& size = limits.get("maxTotalThreadsPerThreadgroup");
      if (!object(limits) || !positive(width) || !positive(size) || size.number < width.number)
        return {{}, "Malformed Metal compute limits"};
      ready.set("computeLimits", record({{"threadExecutionWidth", width}, {"maxTotalThreadsPerThreadgroup", size}}));
    }
    if (result.has("colorFormat")) ready.set("colorFormat", result.get("colorFormat"));
    if (result.has("attachmentConfigApplied")) ready.set("attachmentConfigApplied", result.get("attachmentConfigApplied"));
    if (result.has("blendApplied")) {
      if (!isTrue(result.get("blendApplied"))) return {{}, "Malformed Metal blend acknowledgement"};
      ready.set("blendApplied", result.get("blendApplied"));
    }
    return {record({{"ok", true}, {"result", std::move(ready)}})};
  }
  if (oneOf(kind, {"library"}) && positive(result.get("id")) && result.has("functions")) {
    auto metadata = functions();
    if (metadata.failed()) return metadata;
    return {record({{"ok", true}, {"result", record({{"kind", kind}, {"id", result.get("id")},
        {"functions", metadata.value.get("functions")}})}})};
  }
  const auto& buffers = result.get("buffers");
  const auto& textures = result.get("textures");
  const auto responseResource = [](const Value& item) {
    return hole(item) || (indexedBytes(item) && item.get("index").number < 65536);
  };
  const auto responseTexture = [](const Value& item) { return hole(item) || indexedBytes(item); };
  if (oneOf(kind, {"completed"}) && buffers.kind == PEACH_SERVICE_ARRAY && std::all_of(buffers.items.begin(), buffers.items.end(), responseResource) && (!result.has("textures") || (textures.kind == PEACH_SERVICE_ARRAY && std::all_of(textures.items.begin(), textures.items.end(), responseTexture)))) {
    auto completed = record({{"kind", kind}});
    for (const auto key : {"scissorApplied", "rasterizationApplied", "pipelineSwitchApplied",
         "indexedDrawsApplied", "renderBatchApplied", "privateTexturesApplied", "coreImageStagesApplied", "blitStagesApplied", "imageFilterStagesApplied", "computeStagesApplied",
         "attachmentConfigApplied"}) {
      if (!result.has(key)) continue;
      const auto& applied = result.get(key);
      if (!isTrue(applied)) return {{}, "Malformed Metal command acknowledgement"};
      completed.set(key, applied);
    }
    if (result.has("colorFormat")) completed.set("colorFormat", result.get("colorFormat"));
    for (auto key : {"buffers", "textures"}) {
      if (!result.has(key)) continue;
      auto values = Value::array();
      for (const auto& item : result.get(key).items) values.items.push_back(hole(item) ? item : record({{"index", item.get("index")}, {"bytes", item.get("bytes")}}));
      completed.set(key, std::move(values));
    }
    return {record({{"ok", true}, {"result", std::move(completed)}})};
  }
  return {{}, "Malformed Metal host result"};
}
}
bool metalLibraryBytes(const Value& value, double limit) { return compiled(value, limit); }
WireResult metalDirectContract(WireContract contract, const Value& value) {
  if (contract == WireContract::MetalDirectOperation) return {Value(operation(value))};
  if (contract == WireContract::MetalCompiledLibrary) return {Value(compiled(value, kMaxMetalLibraryBytes))};
  if (contract == WireContract::MetalDimensions) return {Value(dimensions(value))};
  return response(value);
}
}
#pragma clang attribute pop
