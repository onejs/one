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
constexpr double kMaxMetalResourceBytes = 48.0 * 1024.0 * 1024.0;
bool object(const Value& v) { return v.kind == PEACH_SERVICE_OBJECT || v.kind == PEACH_SERVICE_ARRAY; }
bool text(const Value& v) { return v.kind == PEACH_SERVICE_TEXT; }
bool hole(const Value& v) { return !v.defined() && v.text == "hole"; }
bool number(const Value& v) { return v.kind == PEACH_SERVICE_NUMBER && std::isfinite(v.number); }
bool integer(const Value& v) { return number(v) && std::floor(v.number) == v.number; }
bool safe(const Value& v) { return integer(v) && std::abs(v.number) <= 9007199254740991.0; }
bool positive(const Value& v) { return safe(v) && v.number > 0; }
bool oneOf(const Value& v, std::initializer_list<const char*> choices) { return text(v) && std::any_of(choices.begin(), choices.end(), [&](auto s) { return v.text == s; }); }
constexpr uint8_t kB64Valid[256] = {
  0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0, 0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
  0,0,0,0,0,0,0,0,0,0,0,1,0,0,0,1, 1,1,1,1,1,1,1,1,1,1,0,0,0,0,0,0,
  0,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1, 1,1,1,1,1,1,1,1,1,1,1,0,0,0,0,0,
  0,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1, 1,1,1,1,1,1,1,1,1,1,1,0,0,0,0,0,
};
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
  const auto* p = reinterpret_cast<const uint8_t*>(v.text.data());
  for (; offset < end; ++offset) if (!kB64Valid[p[offset]]) return false;
  return true;
}
double base64Length(double bytes) { return std::ceil(bytes / 3) * 4; }
double decodedLength(const std::string& bytes) {
  const auto padding = !bytes.empty() && bytes.back() == '='
      ? (bytes.size() > 1 && bytes[bytes.size() - 2] == '=' ? 2 : 1) : 0;
  return bytes.size() / 4 * 3 - padding;
}
bool binaryPayload(const Value& v) { return (v.kind == PEACH_SERVICE_TEXT && v.raw) || base64(v); }
double binaryByteLength(const Value& v) {
  return v.raw ? static_cast<double>(v.rawBytes().size()) : decodedLength(v.text);
}
bool binaryMatchesSize(const Value& v, double expectedBytes) {
  return v.raw ? (static_cast<double>(v.rawBytes().size()) == expectedBytes)
               : (v.text.size() == base64Length(expectedBytes));
}
bool compiled(const Value& v, double limit) {
  return binaryPayload(v) && binaryByteLength(v) <= limit;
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
bool rgba8OrBgra8Unorm(const Value& v) {
  return oneOf(v, {"rgba8unorm", "bgra8unorm", "rgba8unorm-srgb", "bgra8unorm-srgb"});
}
bool colorFormat(const Value& v) {
  return rgba8OrBgra8Unorm(v) || planeColorFormat(v);
}
bool sampledColorFormat(const Value& v) {
  return colorFormat(v) || oneOf(v, {"a8unorm", "abgr4unorm", "b5g6r5unorm", "a1bgr5unorm", "bgr5a1unorm", "rgb9e5ufloat", "r8unorm-srgb", "rg8unorm-srgb"});
}
std::string colorFormatOr(const Value& v) {
  return v.has("colorFormat") ? v.get("colorFormat").text : "rgba8unorm";
}
bool indexedBytes(const Value& v) {
  return object(v) && nonnegative(v.get("index")) && binaryPayload(v.get("bytes")) &&
      binaryByteLength(v.get("bytes")) <= kMaxMetalResourceBytes;
}
double bufferLength(const Value& v) {
  const auto length = binaryByteLength(v.get("bytes"));
  if (!v.has("zeroFill")) return length;
  return positive(v.get("zeroFill")) ? length + v.get("zeroFill").number : kMaxMetalResourceBytes + 1;
}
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
bool privateMipRange(const Value& v, bool allowViewRange = false) {
  const auto& levels = v["mipLevelCount"];
  const auto& level = v["mipLevel"];
  const auto& range = v["viewMipLevelCount"];
  if (!levels.defined()) return !level.defined() && !range.defined();
  if (!positive(levels) || levels.number > 32 ||
      std::ldexp(1.0, int(levels.number) - 1) > std::max({v["width"].number, v["height"].number, v["depth"].number})) return false;
  if (!level.defined()) return !range.defined();
  if (!nonnegative(level) || level.number >= levels.number) return false;
  return !range.defined() || (allowViewRange && positive(range) && level.number + range.number <= levels.number);
}
double mipDimension(const Value& texture, const char* key) {
  return std::max(1.0, std::floor(std::ldexp(texture.get(key).number, -int(texture.get("mipLevel").number))));
}
// a 3d mip has fewer planes than the texture that owns it.
bool validVolumeLayer(const Value& v, double count = 1) {
  if (!v.has("depthLayer")) return count == 1 && v["depth"].number == 1;
  return validDepthLayer(v, count) && v["depthLayer"][1].same(v["depth"]) &&
      v["depthLayer"][0].number + count <= mipDimension(v, "depth");
}
bool texture(const Value& v, double limit, bool registration = false) {
  if (!indexedBytes(v) || !positive(v.get("width")) || !positive(v.get("height"))) return false;
  const auto bytes = v.get("bytes").rawBytes();
  const auto& format = v.get("format");
  const auto& layers = v.get("arrayLength");
  const auto& levels = v.get("mipLevelCount");
  const bool arrayed = layers.defined(), cube = v.has("cube");
  const bool storage = v.has("storageWrite"), gpu = v.has("privateTexture");
  const bool attached = v.has("attachment"), hasLevels = levels.defined();
  const bool volume = v.has("depth");
  if (volume && (!positive(v.get("depth")) || arrayed || cube || v.has("generateMipmaps"))) return false;
  const bool layered = arrayed || cube;
  if ((volume || layered) && (attached || (storage && !gpu))) return false;
  if (v.has("depthLayer") && !gpu) return false;
  if (arrayed && !positive(layers)) return false;
  if (cube && (!isTrue(v.get("cube")) || v.get("width").number != v.get("height").number)) return false;
  if (storage && (!isTrue(v.get("storageWrite")) || !colorFormat(format))) return false;
  if (v.has("srgbView") && (!gpu || !isTrue(v.get("srgbView")) ||
      storage || format.text != "rgba8unorm")) return false;
  const double slices = (cube ? 6 : 1) * (arrayed ? layers.number : 1);
  if (gpu)
    return positive(v.get("privateTexture")) && (!volume || colorFormat(format)) && !attached && privateMipRange(v, true) &&
        (colorFormat(format) || oneOf(format, {"depth16unorm", "depth32float", "depth32float-stencil8"})) &&
        validDepthLayer(v, slices) && bytes.empty();
  if (v.has("mipLevel") || v.has("viewMipLevelCount") || (hasLevels &&
      (attached || storage || !positive(levels) || levels.number > 32))) return false;
  double width = v.get("width").number, height = v.get("height").number;
  double depth = volume ? v.get("depth").number : 1;
  const auto layout = metalTexelLayout(format.text);
  if (layout.compressed() && (!text(format) || volume)) return false;
  const auto levelBytes = [&] {
    return double(layout.columns(uint32_t(width))) * layout.rows(uint32_t(height)) * depth * layout.bytes;
  };
  double size = levelBytes();
  for (int level = 1; level < levels.number; ++level) {
    if (width == 1 && height == 1 && depth == 1) return false;
    width = std::max(1.0, std::floor(width / 2));
    height = std::max(1.0, std::floor(height / 2));
    depth = std::max(1.0, std::floor(depth / 2));
    size += levelBytes();
  }
  size *= slices;
  if (v.has("generateMipmaps"))
    return registration && isTrue(v.get("generateMipmaps")) && levels.number > 1 &&
        !cube && !arrayed && rgba8OrBgra8Unorm(format) &&
        size <= limit && binaryMatchesSize(v.get("bytes"), v.get("width").number * v.get("height").number * 4);
  if (storage)
    return nonnegative(v.get("attachment")) && size <= limit &&
        (bytes.empty() || binaryMatchesSize(v.get("bytes"), size));
  if (v.has("format") && !layout.compressed() &&
      (format.text == "rgba8unorm" || !sampledColorFormat(format))) return false;
  return size <= limit && (attached
      ? !v.has("format") && nonnegative(v.get("attachment")) && bytes.empty()
      : binaryMatchesSize(v.get("bytes"), size));
}
bool isAddressMode(const Value& v) {
  if (!text(v)) return false;
  const std::string_view s = v.text;
  return s == "clamp-to-edge" || s == "repeat" || s == "mirror-repeat" || s == "mirror-clamp-to-edge";
}
bool isFilterMode(const Value& v) {
  return text(v) && (v.text == "nearest" || v.text == "linear");
}
bool sampler(const Value& v, int* outIndex = nullptr) {
  if (!object(v)) return false;
  const Value *pIdx = nullptr, *pAniso = nullptr, *pMinLod = nullptr, *pMaxLod = nullptr,
      *pAxes = nullptr, *pColor = nullptr, *pPixel = nullptr, *pAddrU = nullptr, *pAddrV = nullptr,
      *pAddrW = nullptr, *pMinF = nullptr, *pMagF = nullptr, *pMipF = nullptr, *pCmp = nullptr;
  for (size_t i = 0; i < v.keys.size(); ++i) {
    const std::string_view k = v.keys[i];
    if (k.empty()) continue;
    const Value* val = &v.items[i];
    switch (k[0]) {
      case 'a':
        if (k == "addressU") pAddrU = val;
        else if (k == "addressV") pAddrV = val;
        else if (k == "addressW") pAddrW = val;
        break;
      case 'b':
        if (k == "borderAxes") pAxes = val;
        else if (k == "borderColor") pColor = val;
        break;
      case 'c': if (k == "compare") pCmp = val; break;
      case 'i': if (k == "index") pIdx = val; break;
      case 'l':
        if (k == "lodMinClamp") pMinLod = val;
        else if (k == "lodMaxClamp") pMaxLod = val;
        break;
      case 'm':
        if (k == "minFilter") pMinF = val;
        else if (k == "magFilter") pMagF = val;
        else if (k == "mipmapFilter") pMipF = val;
        else if (k == "maxAnisotropy") pAniso = val;
        break;
      case 'p': if (k == "pixel") pPixel = val; break;
    }
  }
  if (!pIdx || !integer(*pIdx) || pIdx->number < 0 || pIdx->number >= 31) return false;
  if (pAniso && (!integer(*pAniso) || pAniso->number < 1 || pAniso->number > 16)) return false;
  if (pAxes && (!positive(*pAxes) || pAxes->number > 7)) return false;
  if (pColor && (!pAxes || !nonnegative(*pColor) || pColor->number > 2)) return false;
  if (pPixel && !isTrue(*pPixel)) return false;
  if (!pMinF || !isFilterMode(*pMinF) || !pMagF || !isFilterMode(*pMagF)) return false;
  if (pCmp && (!nonnegative(*pCmp) || pCmp->number > 7)) return false;
  if (pMipF && !isFilterMode(*pMipF)) return false;
  if ((pMinLod && !number(*pMinLod)) || (pMaxLod && !number(*pMaxLod))) return false;
  const double lower = pMinLod ? pMinLod->number : 0;
  const double upper = pMaxLod ? pMaxLod->number : 32;
  if (!(lower >= 0 && lower <= upper && upper <= std::numeric_limits<float>::max())) return false;
  bool specialize = pPixel != nullptr || pAxes != nullptr;
  const unsigned axesBits = pAxes ? static_cast<unsigned>(pAxes->number) : 0;
  const Value* addrs[3] = {pAddrU, pAddrV, pAddrW};
  for (unsigned i = 0; i < 3; ++i) {
    const Value* mode = addrs[i];
    if (i == 2 && !mode) break;
    if (!mode || !isAddressMode(*mode)) return false;
    if ((pPixel || (axesBits & (1u << i))) && mode->text != "clamp-to-edge") return false;
    specialize |= mode->text == "mirror-clamp-to-edge";
  }
  if (specialize && (pIdx->number >= 16 || (pPixel && upper != 0) || (pAniso && pAniso->number > 1) ||
      (pCmp && pCmp->number != 0) || pMinF->text != pMagF->text)) return false;
  if (outIndex) *outIndex = static_cast<int>(pIdx->number);
  return true;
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
  for (auto key : {"buffers", "textures"}) for (const auto& item : v.get(key).items) total += binaryByteLength(item.get("bytes"));
  return total;
}
bool validSwizzle(const Value& v) {
  return text(v) && v.text.size() == 4 && v.text.find_first_not_of("rgba01") == std::string::npos;
}
bool gpuAddressPair(const Value& v) {
  return v.kind == PEACH_SERVICE_ARRAY && v.items.size() == 2 &&
      nonnegative(v.items[0]) && v.items[0].number <= 4294967295.0 &&
      nonnegative(v.items[1]) && v.items[1].number <= 4294967295.0;
}
bool residentBuffersList(const Value& v) {
  if (v.kind != PEACH_SERVICE_ARRAY || v.items.size() > 4096) return false;
  for (const auto& item : v.items) {
    if (!object(item)) return false;
    if (!nonnegative(item.get("renderBuffer")) || item.get("renderBuffer").number > 65535) return false;
    if (item.has("offset") && !nonnegative(item.get("offset"))) return false;
    if (item.has("size") && !positive(item.get("size"))) return false;
    if (item.has("gpuAddress") && !gpuAddressPair(item.get("gpuAddress"))) return false;
    if (item.has("writable") && !isTrue(item.get("writable"))) return false;
  }
  return true;
}
// a tensor's buffer index, then sixteen extents and sixteen element strides.
bool tensorDescriptors(const Value& v) {
  return v.kind == PEACH_SERVICE_ARRAY && v.items.size() <= 31 &&
      std::all_of(v.items.begin(), v.items.end(), [](const Value& t) {
        return t.kind == PEACH_SERVICE_ARRAY && t.items.size() == 33 && nonnegative(t.items[0]) && t.items[0].number < 31 &&
            std::all_of(t.items.begin(), t.items.end(), [](const Value& n) { return nonnegative(n) && n.number <= UINT32_MAX; });
      });
}
bool bindings(const Value& v, double limit, size_t renderTextures = 0, double* outBytes = nullptr,
              bool rejectAttachmentTex = false) {
  if (!object(v)) return false;
  const Value *pBuffers = nullptr, *pTextures = nullptr, *pSamplers = nullptr, *pResident = nullptr;
  for (size_t i = 0; i < v.keys.size(); ++i) {
    const std::string_view k = v.keys[i];
    if (k == "buffers") pBuffers = &v.items[i];
    else if (k == "textures") pTextures = &v.items[i];
    else if (k == "samplers") pSamplers = &v.items[i];
    else if (k == "residentBuffers") pResident = &v.items[i];
    else if (k == "tensors" && !tensorDescriptors(v.items[i])) return false;
  }
  if (!pBuffers || !pTextures || !pSamplers ||
      pBuffers->kind != PEACH_SERVICE_ARRAY || pTextures->kind != PEACH_SERVICE_ARRAY ||
      pSamplers->kind != PEACH_SERVICE_ARRAY ||
      pBuffers->items.size() > kMetalBufferBindings ||
      pTextures->items.size() > kMetalTextureSlots || pSamplers->items.size() > 31) return false;
  if (pResident && !residentBuffersList(*pResident)) return false;
  double totalBytes = 0;
  if (!pBuffers->items.empty()) {
    std::bitset<kMetalBufferBindings> slots;
    for (const auto& item : pBuffers->items) {
      if (!object(item)) return false;
      const Value *idx = nullptr, *rb = nullptr, *off = nullptr, *sz = nullptr, *b = nullptr, *addr = nullptr;
      for (size_t i = 0; i < item.keys.size(); ++i) {
        const std::string_view k = item.keys[i];
        if (k == "index") idx = &item.items[i];
        else if (k == "renderBuffer") rb = &item.items[i];
        else if (k == "offset") off = &item.items[i];
        else if (k == "size") sz = &item.items[i];
        else if (k == "bytes") b = &item.items[i];
        else if (k == "gpuAddress") addr = &item.items[i];
      }
      if (!idx || !nonnegative(*idx)) return false;
      if (addr && !gpuAddressPair(*addr)) return false;
      if (rb) {
        if (idx->number >= (sz ? kMetalBufferBindings : 31) ||
            (sz && !positive(*sz)) || !nonnegative(*rb) || rb->number > 65535 ||
            !off || !nonnegative(*off) || off->number >= kMaxMetalResourceBytes || b)
          return false;
      } else {
        if (idx->number >= 31 || !b || !binaryPayload(*b) || b->rawBytes().empty() ||
            binaryByteLength(*b) > kMaxMetalResourceBytes)
          return false;
        totalBytes += binaryByteLength(*b);
      }
      const auto slot = static_cast<size_t>(idx->number);
      if (slots.test(slot)) return false;
      slots.set(slot);
    }
  }
  if (!pTextures->items.empty()) {
    std::bitset<kMetalTextureSlots> slots;
    for (const auto& item : pTextures->items) {
      if (!object(item)) return false;
      const Value *pAtt = nullptr, *pSwiz = nullptr, *pRt = nullptr, *pIdx = nullptr,
          *pSw = nullptr, *pFmt = nullptr, *pBytes = nullptr;
      for (size_t i = 0; i < item.keys.size(); ++i) {
        const std::string_view k = item.keys[i];
        if (k.empty()) continue;
        const Value* val = &item.items[i];
        switch (k[0]) {
          case 'a': if (k == "attachment") pAtt = val; break;
          case 'b': if (k == "bytes") pBytes = val; break;
          case 'f': if (k == "format") pFmt = val; break;
          case 'i': if (k == "index") pIdx = val; break;
          case 'r': if (k == "renderTexture") pRt = val; break;
          case 's':
            if (k == "swizzle") pSwiz = val;
            else if (k == "storageWrite") pSw = val;
            break;
        }
      }
      if (rejectAttachmentTex && pAtt) return false;
      if (pSwiz && (!validSwizzle(*pSwiz) || pSw ||
          (pFmt && oneOf(*pFmt, {"depth16unorm", "depth32float", "depth32float-stencil8"})))) return false;
      if (pRt) {
        if (!pIdx || !nonnegative(*pIdx) || pIdx->number >= kMetalTextureSlots || !nonnegative(*pRt) ||
            pRt->number >= renderTextures || item.keys.size() != (pSwiz ? 3u : 2u)) return false;
        const auto slot = static_cast<size_t>(pIdx->number);
        if (slots.test(slot)) return false;
        slots.set(slot);
      } else {
        if (!texture(item, limit)) return false;
        if (!pIdx || pIdx->number >= kMetalTextureSlots) return false;
        const auto slot = static_cast<size_t>(pIdx->number);
        if (slots.test(slot)) return false;
        slots.set(slot);
        if (pBytes) totalBytes += binaryByteLength(*pBytes);
      }
    }
  }
  if (!pSamplers->items.empty()) {
    std::bitset<31> slots;
    for (const auto& item : pSamplers->items) {
      int idx = 0;
      if (!sampler(item, &idx)) return false;
      const auto slot = static_cast<size_t>(idx);
      if (slots.test(slot)) return false;
      slots.set(slot);
    }
  }
  if (totalBytes > limit) return false;
  if (outBytes) *outBytes += totalBytes;
  return true;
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
        (layout.has("stepRate") && (!isTrue(layout.get("perInstance")) ||
          !boundedInteger(layout.get("stepRate"), 2, INT32_MAX))) ||
        attributes.kind != PEACH_SERVICE_ARRAY || attributes.items.empty() || attributes.items.size() > 31)
      return false;
    for (const auto& attribute : attributes.items) {
      if (!object(attribute) || !boundedInteger(attribute.get("index"), 0, 30) ||
          !(boundedInteger(attribute.get("format"), 1, 42) || boundedInteger(attribute.get("format"), 45, 55)) ||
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
bool tessellationField(const Value& v) {
  return object(v) && boundedInteger(v.get("location"), 0, 30) &&
      boundedInteger(v.get("bufferIndex"), 0, 30) &&
      nonnegative(v.get("offset")) && v.get("offset").number <= 65536 &&
      boundedInteger(v.get("stride"), 1, 65536) &&
      text(v.get("format")) && !v.get("format").text.empty();
}
bool pipeline(const Value& v) {
  const bool isMesh = v.has("mesh");
  if (!object(v) || !boundedInteger(v.get("id"), 1, INT32_MAX)) return false;
  if (v.has("fragmentLibraryId") && !boundedInteger(v.get("fragmentLibraryId"), 1, INT32_MAX)) return false;
  if (isMesh) {
    if (!text(v.get("mesh")) || v.get("mesh").text.empty() || v.has("vertex") || v.has("vertexLayouts")) return false;
    if (v.has("object") && (!text(v.get("object")) || v.get("object").text.empty())) return false;
    if (v.has("objectLibraryId") && (!v.has("object") || !boundedInteger(v.get("objectLibraryId"), 1, INT32_MAX))) return false;
    if (v.has("meshLibraryId") && !boundedInteger(v.get("meshLibraryId"), 1, INT32_MAX)) return false;
    if (v.has("payloadMemoryLength") && !boundedInteger(v.get("payloadMemoryLength"), 0, 32768)) return false;
    if (v.has("maxTotalThreadgroupsPerMeshGrid") && !boundedInteger(v.get("maxTotalThreadgroupsPerMeshGrid"), 1, 65536)) return false;
  } else {
    if (v.has("object") || v.has("objectLibraryId") || v.has("meshLibraryId") ||
        v.has("payloadMemoryLength") || v.has("maxTotalThreadgroupsPerMeshGrid")) return false;
    if ((v.has("vertexLayouts") && !vertexLayouts(v.get("vertexLayouts"))) ||
        !text(v.get("vertex")) || v.get("vertex").text.empty()) return false;
  }
  return (!v.has("depthOnly") || (depthOnly(v) && !pipelineDepthFormat(v).empty())) &&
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
      (!v.has("depthStencilFormat") || depthStencilFormat(v.get("depthStencilFormat"))) &&
      (!v.has("tessellationPartitionMode") || (!isMesh && oneOf(v.get("tessellationPartitionMode"), {"pow2", "integer", "fractionalOdd", "fractionalEven"}))) &&
      (!v.has("tessellationFactorStepFunction") || (!isMesh && oneOf(v.get("tessellationFactorStepFunction"), {"constant", "perPatch", "perInstance", "perPatchAndPerInstance"}))) &&
      (!v.has("tessellationOutputWindingOrder") || (!isMesh && oneOf(v.get("tessellationOutputWindingOrder"), {"clockwise", "counterClockwise"}))) &&
      (!v.has("tessellationControlPointIndexType") || (!isMesh && oneOf(v.get("tessellationControlPointIndexType"), {"none", "uint16", "uint32"}))) &&
      (!v.has("maxTessellationFactor") || (!isMesh && boundedInteger(v.get("maxTessellationFactor"), 1, 64))) &&
      (!v.has("tessellationFactorScaleEnabled") || (!isMesh && isTrue(v.get("tessellationFactorScaleEnabled")))) &&
      (!v.has("tessellationPatchFields") || (!isMesh && v.get("tessellationPatchFields").kind == PEACH_SERVICE_ARRAY &&
        v.get("tessellationPatchFields").items.size() <= 32 &&
        std::all_of(v.get("tessellationPatchFields").items.begin(), v.get("tessellationPatchFields").items.end(), tessellationField))) &&
      (!v.has("tessellationControlPointFields") || (!isMesh && v.get("tessellationControlPointFields").kind == PEACH_SERVICE_ARRAY &&
        v.get("tessellationControlPointFields").items.size() <= 32 &&
        std::all_of(v.get("tessellationControlPointFields").items.begin(), v.get("tessellationControlPointFields").items.end(), tessellationField)));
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
  return v.items[2].number >= 0 && v.items[3].number >= 0 &&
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
  return !v.has("offset") && binaryPayload(v.get("bytes")) && binaryByteLength(v.get("bytes")) == count * width;
}
bool patchesDraw(const Value& v) {
  if (!object(v)) return false;
  if (!boundedInteger(v.get("controlPointCount"), 0, 32) ||
      !boundedInteger(v.get("patchStart"), 0, UINT32_MAX) ||
      !boundedInteger(v.get("patchCount"), 1, 65536) ||
      !boundedInteger(v.get("factorBuffer"), 0, 65535) ||
      !boundedInteger(v.get("factorOffset"), 0, kMaxMetalResourceBytes) ||
      (static_cast<uint64_t>(v.get("factorOffset").number) & 1u) != 0) return false;
  if (v.has("factorInstanceStride") &&
      (!boundedInteger(v.get("factorInstanceStride"), 0, kMaxMetalResourceBytes) ||
       (static_cast<uint64_t>(v.get("factorInstanceStride").number) & 1u) != 0)) return false;
  if (v.has("factorScale") && (!number(v.get("factorScale")) || v.get("factorScale").number <= 0.0)) return false;
  if (v.has("patchIndexBuffer") && !boundedInteger(v.get("patchIndexBuffer"), 0, 65535)) return false;
  if (v.has("patchIndexOffset") &&
      (!boundedInteger(v.get("patchIndexOffset"), 0, kMaxMetalResourceBytes) ||
       (static_cast<uint64_t>(v.get("patchIndexOffset").number) & 3u) != 0)) return false;
  if (v.has("controlPointIndexBuffer") && !boundedInteger(v.get("controlPointIndexBuffer"), 0, 65535)) return false;
  if (v.has("controlPointIndexOffset") &&
      (!boundedInteger(v.get("controlPointIndexOffset"), 0, kMaxMetalResourceBytes) ||
       (static_cast<uint64_t>(v.get("controlPointIndexOffset").number) & 1u) != 0)) return false;
  if (v.has("patchInBuffer") && !boundedInteger(v.get("patchInBuffer"), 0, 65535)) return false;
  if (v.has("patchInOffset") &&
      (!boundedInteger(v.get("patchInOffset"), 0, kMaxMetalResourceBytes) ||
       (static_cast<uint64_t>(v.get("patchInOffset").number) & 3u) != 0)) return false;
  if (v.has("cpInBuffer") && !boundedInteger(v.get("cpInBuffer"), 0, 65535)) return false;
  if (v.has("cpInOffset") &&
      (!boundedInteger(v.get("cpInOffset"), 0, kMaxMetalResourceBytes) ||
       (static_cast<uint64_t>(v.get("cpInOffset").number) & 3u) != 0)) return false;
  return true;
}
bool meshDraw(const Value& v, double limit, size_t renderTextures, double* outBytes, bool rejectAttachmentTex) {
  if (!object(v)) return false;
  if (!dimensions(v.get("meshThreadgroup"))) return false;
  if (v.has("objectThreadgroup") && !dimensions(v.get("objectThreadgroup"))) return false;
  const int gridModes = (v.has("threadgroups") ? 1 : 0) + (v.has("threads") ? 1 : 0) + (v.has("indirect") ? 1 : 0);
  if (gridModes != 1) return false;
  if (v.has("threadgroups") && !dimensions(v.get("threadgroups"))) return false;
  if (v.has("threads") && !dimensions(v.get("threads"))) return false;
  if (v.has("indirect") && !indirectArgs(v.get("indirect"), 12)) return false;
  if (v.has("object") && !bindings(v.get("object"), limit, renderTextures, outBytes, rejectAttachmentTex)) return false;
  if (v.has("objectThreadgroupMemory")) {
    const auto& mem = v.get("objectThreadgroupMemory");
    if (mem.kind != PEACH_SERVICE_ARRAY || mem.items.size() > 31) return false;
    for (const auto& entry : mem.items)
      if (!boundedInteger(entry, 0, 32768) || (static_cast<uint64_t>(entry.number) & 15u) != 0) return false;
  }
  if (v.has("payloadMemoryLength") && !boundedInteger(v.get("payloadMemoryLength"), 0, 32768)) return false;
  if (v.has("maxTotalThreadgroupsPerMeshGrid") && !boundedInteger(v.get("maxTotalThreadgroupsPerMeshGrid"), 1, 65536)) return false;
  return true;
}
struct DrawFields {
  const Value *vertex = nullptr, *fragment = nullptr, *indirect = nullptr, *indices = nullptr, *patches = nullptr, *mesh = nullptr;
  const Value *topology = nullptr, *start = nullptr, *count = nullptr, *instances = nullptr;
  const Value *firstInstance = nullptr, *pipeline = nullptr, *viewport = nullptr, *viewports = nullptr, *raster = nullptr;
  const Value *stencil = nullptr, *stencilRef = nullptr, *blendColor = nullptr, *depthBias = nullptr;
  const Value *depth = nullptr, *visOffset = nullptr, *visCounting = nullptr, *scissor = nullptr, *scissors = nullptr;
  const Value* amplification = nullptr;
};
DrawFields scanDraw(const Value& v) {
  DrawFields f;
  for (size_t i = 0; i < v.keys.size(); ++i) {
    const std::string_view k = v.keys[i];
    if (k.empty()) continue;
    const Value* val = &v.items[i];
    switch (k[0]) {
      case 'a': if (k == "amplification") f.amplification = val; break;
      case 'b': if (k == "blendColor") f.blendColor = val; break;
      case 'c': if (k == "count") f.count = val; break;
      case 'd':
        if (k == "depth") f.depth = val;
        else if (k == "depthBias") f.depthBias = val;
        break;
      case 'f':
        if (k == "fragment") f.fragment = val;
        else if (k == "firstInstance") f.firstInstance = val;
        break;
      case 'i':
        if (k == "instances") f.instances = val;
        else if (k == "indices") f.indices = val;
        else if (k == "indirect") f.indirect = val;
        break;
      case 'm': if (k == "mesh") f.mesh = val; break;
      case 'p':
        if (k == "pipeline") f.pipeline = val;
        else if (k == "patches") f.patches = val;
        break;
      case 'r': if (k == "rasterization") f.raster = val; break;
      case 's':
        if (k == "start") f.start = val;
        else if (k == "scissor") f.scissor = val;
        else if (k == "scissors") f.scissors = val;
        else if (k == "stencil") f.stencil = val;
        else if (k == "stencilReference") f.stencilRef = val;
        break;
      case 't': if (k == "topology") f.topology = val; break;
      case 'v':
        if (k == "vertex") f.vertex = val;
        else if (k == "viewport") f.viewport = val;
        else if (k == "viewports") f.viewports = val;
        else if (k == "visibilityOffset") f.visOffset = val;
        else if (k == "visibilityCounting") f.visCounting = val;
        break;
    }
  }
  return f;
}
bool draw(const Value& v, const DrawFields& f, double limit, size_t renderTextures,
          double* outBytes = nullptr, bool rejectAttachmentTex = false) {
  if (!object(v) || !f.vertex || !f.fragment ||
      !bindings(*f.vertex, limit, renderTextures, outBytes, rejectAttachmentTex) ||
      !bindings(*f.fragment, limit, renderTextures, outBytes, rejectAttachmentTex)) return false;
  const bool indirect = f.indirect != nullptr;
  const bool indexed = f.indices != nullptr;
  const bool hasPatches = f.patches != nullptr;
  const bool hasMesh = f.mesh != nullptr;
  if (!hasMesh) {
    for (const auto& t : f.vertex->get("textures").items)
      if (t.has("storageWrite")) return false;
  }
  const std::string_view topoText = f.topology ? std::string_view(f.topology->text) : std::string_view{};
  if (hasMesh) {
    if (!meshDraw(*f.mesh, limit, renderTextures, outBytes, rejectAttachmentTex) ||
        hasPatches || indirect || indexed || f.topology || f.start || f.count || f.instances || f.firstInstance)
      return false;
  } else if (hasPatches) {
    if (!patchesDraw(*f.patches) || indirect || indexed || f.topology ||
        !f.instances || !boundedInteger(*f.instances, 1, UINT32_MAX) ||
        (f.firstInstance && !boundedInteger(*f.firstInstance, 0, UINT32_MAX))) return false;
  } else if (indirect) {
    if (!indirectArgs(*f.indirect, indexed ? 20 : 16) ||
        f.start || f.count || f.instances || f.firstInstance ||
        topoText == "point" ||
        (indexed && !indices(*f.indices, 0, false, true))) return false;
  } else {
    if (!f.start || !boundedInteger(*f.start, 0, UINT32_MAX) ||
        !f.count || !boundedInteger(*f.count, 1, UINT32_MAX) ||
        !f.instances || !boundedInteger(*f.instances, 1, UINT32_MAX) ||
        (indexed && (f.start->number || !indices(*f.indices, f.count->number, topoText == "point"))) ||
        (f.firstInstance && (indexed || !boundedInteger(*f.firstInstance, 0, UINT32_MAX)))) return false;
  }
  if (indexed && outBytes) *outBytes += binaryByteLength(f.indices->get("bytes"));
  return (!f.pipeline || pipeline(*f.pipeline)) &&
      (!f.topology || oneOf(*f.topology, {"triangle-strip", "line", "line-strip"}) ||
        (!indirect && oneOf(*f.topology, {"point"}) &&
         f.count->number * f.instances->number <= UINT32_MAX)) &&
      (!f.viewport || viewport(*f.viewport)) &&
      (!f.viewports || (!f.viewport && f.viewports->kind == PEACH_SERVICE_ARRAY &&
        !f.viewports->items.empty() && f.viewports->items.size() <= 16 &&
        std::all_of(f.viewports->items.begin(), f.viewports->items.end(), viewport))) &&
      (!f.raster || (object(*f.raster) && oneOf(f.raster->get("frontFace"), {"cw", "ccw"}) &&
        oneOf(f.raster->get("cullMode"), {"none", "front", "back"}) &&
        (!f.raster->has("wireframe") || ((!f.topology || topoText == "triangle-strip") &&
          isTrue(f.raster->get("wireframe")))) &&
        (!f.raster->has("unclippedDepth") || isTrue(f.raster->get("unclippedDepth"))))) &&
      (!f.stencil || stencilState(*f.stencil)) &&
      (!f.stencilRef || boundedInteger(*f.stencilRef, 0, UINT32_MAX)) &&
      (!f.blendColor || (tuple(*f.blendColor, 4) && std::all_of(f.blendColor->items.begin(), f.blendColor->items.end(), number))) &&
      (!f.depthBias || (tuple(*f.depthBias, 3) &&
        std::all_of(f.depthBias->items.begin(), f.depthBias->items.end(), [](const auto& component) {
          return number(component) && std::abs(component.number) <= std::numeric_limits<float>::max();
        }))) &&
      (!f.depth || (tuple(*f.depth, 2) && boundedInteger(f.depth->items[0], 0, 7) &&
        f.depth->items[1].kind == PEACH_SERVICE_BOOLEAN)) &&
      (!f.amplification || (tuple(*f.amplification, 3) && boundedInteger(f.amplification->items[0], 0, 15) &&
        boundedInteger(f.amplification->items[1], 0, 65535) && boundedInteger(f.amplification->items[2], 0, 65535))) &&
      (!f.visCounting || (f.visOffset && isTrue(*f.visCounting))) &&
      (!f.visOffset || (boundedInteger(*f.visOffset, 0, kMaxMetalResourceBytes - 8) &&
        static_cast<uint64_t>(f.visOffset->number) % 8 == 0));
}
bool renderPass(const Value& v, double limit, size_t renderTextures, bool binary,
                double& payload, bool rejectAttachmentTex = false) {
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
  const auto validSubresourceMip = [&](const Value& mip) {
    return object(mip) &&
        boundedInteger(mip.get("width"), 1, INT32_MAX) && boundedInteger(mip.get("height"), 1, INT32_MAX) &&
        mip.has("mipLevel") && privateMipRange(mip) &&
        (!mip.has("layer") || validLayer(mip.get("layer"))) &&
        (!mip.has("volume") || (!mip.has("layer") && isTrue(mip.get("volume")) &&
          boundedInteger(mip.get("depth"), 1, INT32_MAX) &&
          boundedInteger(mip.get("depthPlane"), 0, mipDimension(mip, "depth") - 1))) &&
        mipDimension(mip, "width") == width && mipDimension(mip, "height") == height;
  };
  if (v.has("depthLayer") && (!v.has("privateDepthTexture") || v.has("samples") || !validDepthLayer(v))) return false;
  if (v.has("depthMip") && (!v.has("privateDepthTexture") || v.has("samples") || v.has("depthLayer") ||
      !validSubresourceMip(v.get("depthMip")))) return false;
  if (v.has("privateDepthTexture") &&
      (depthFormat.empty() || !boundedInteger(v.get("privateDepthTexture"), 1, INT32_MAX)))
    return false;
  const auto& resolveDepth = v.get("resolveDepthTexture");
  if (v.has("resolveDepthTexture") && (!hasDepth || !v.has("samples") || v.has("depthLayer") ||
      !boundedInteger(resolveDepth, 1, INT32_MAX) || resolveDepth.same(v.get("privateDepthTexture")) ||
      resolveDepth.same(v.get("privateTexture")) || resolveDepth.same(v.get("privateMultisampleTexture")))) return false;
  if (v.has("resolveDepthFormat") && (!v.has("resolveDepthTexture") ||
      !(depthFormat == "depth32float-stencil8"
          ? oneOf(v.get("resolveDepthFormat"), {"depth16unorm", "depth32float"})
          : oneOf(v.get("resolveDepthFormat"), {"depth32float-stencil8"})))) return false;
  if (v.has("resolveDepthMip") && (!v.has("resolveDepthTexture") || !validSubresourceMip(v.get("resolveDepthMip")))) return false;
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
  MetalReadbackBudget shared{binary};
  for (size_t i = 0; i <= colors.items.size() && !v.has("depthOnly"); ++i) {
    const auto& color = i ? colors.items[i - 1] : v;
    const auto& clear = color.get("clear");
    const bool msaaOnly = v.has("samples") && color.has("privateMultisampleTexture") &&
        !color.has("privateTexture") && !color.has("attachment") && color.get("bytes").rawBytes().empty();
    if (!binaryPayload(color.get("bytes")) || (color.has("colorFormat") && !colorFormat(color.get("colorFormat"))) ||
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
      if (!color.has("privateTexture") || !validSubresourceMip(color.get("colorMip"))) return false;
    }
    if (color.has("privateTexture")) {
      if (!boundedInteger(color.get("privateTexture"), 1, INT32_MAX) || !color.get("bytes").rawBytes().empty() ||
          color.get("privateTexture").same(resolveDepth) ||
          color.get("privateTexture").same(v.get("privateDepthTexture"))) return false;
    } else if (!msaaOnly) {
      shared.add(width * height * texelSize(colorFormatOr(color)));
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
  if (!object(v) || !oneOf(v.get("type"), {"render"}) || !shared.fits(limit) ||
      (p.kind != PEACH_SERVICE_NULL && (!pipeline(p) || !matches(p))) ||
      !positive(v.get("width")) || !positive(v.get("height")) ||
      (v.has("samples") && !boundedInteger(v.get("samples"), 4, 4)) ||
      (v.has("depthStencilFormat") && !depthStencilFormat(v.get("depthStencilFormat"))) ||
      (hasDepth && (!number(depth) || depth.number < 0 || depth.number > 1)) ||
      (v.has("clearStencil") && (!hasStencil || !boundedInteger(v.get("clearStencil"), 0, UINT32_MAX))) ||
      (v.has("visibilityBuffer") && !boundedInteger(v.get("visibilityBuffer"), 0, 65535)) ||
      draws.kind != PEACH_SERVICE_ARRAY || draws.items.size() > 65536 ||
      (p.kind == PEACH_SERVICE_NULL && !draws.items.empty())) return false;
  payload += binaryByteLength(v.get("bytes"));
  for (const auto& color : colors.items) payload += binaryByteLength(color.get("bytes"));
  const bool hasVisBuf = v.has("visibilityBuffer");
  for (const auto& item : draws.items) {
    if (hole(item)) continue;
    const auto f = scanDraw(item);
    if (!draw(item, f, limit, renderTextures, &payload, rejectAttachmentTex) ||
        (f.scissor && !scissorRect(*f.scissor, width, height)) ||
        (f.scissors && (f.scissor || f.scissors->kind != PEACH_SERVICE_ARRAY ||
          f.scissors->items.empty() || f.scissors->items.size() > 16 ||
          !std::all_of(f.scissors->items.begin(), f.scissors->items.end(),
                       [&](const Value& r) { return scissorRect(r, width, height); }))) ||
        ((f.depth || f.depthBias) && !hasDepth) ||
        ((f.stencil || f.stencilRef) && !hasStencil) ||
        (f.visOffset && !hasVisBuf) ||
        (f.pipeline && !matches(*f.pipeline))) return false;
    const auto& fragTextures = f.fragment->get("textures").items;
    if (!fragTextures.empty()) {
      for (const auto& tex : fragTextures) {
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
    if (!region || !colorFormat(v.get("format")) || !positive(depth) ||
        !validVolumeLayer(v)) return false;
  }
  return object(v) && positive(v.get("id")) && positive(v.get("width")) &&
      positive(v.get("height")) &&
      (colorFormat(v.get("format")) || (region && depthStencilFormat(v.get("format"))));
}
double textureBytes(const Value& texture) {
  return texture.get("width").number * texture.get("height").number *
      texelSize(texture.get("format").text);
}
bool renderTexture(const Value& v, bool transfer = false) {
  if (v.has("mipLevel") || v.has("mipLevelCount") || v.has("depthLayer") || v.has("depth"))
    return transfer && privateTexture(v, transfer) && privateMipRange(v);
  return privateTexture(v, transfer) || (object(v) && !v.has("id") && positive(v.get("width")) &&
      positive(v.get("height")) && colorFormat(v.get("format")) && binaryPayload(v.get("bytes")) &&
      binaryByteLength(v.get("bytes")) <= kMaxMetalResourceBytes &&
      (!v.has("attachment") || nonnegative(v.get("attachment"))));
}
bool blitRegion(const Value& texture, const Value& origin, const Value& size) {
  return (size.items.size() == 2 || (texture.has("depth") && validVolumeLayer(texture, size.items[2].number))) &&
      tuple(origin, 2) && nonnegative(origin.items[0]) && nonnegative(origin.items[1]) &&
      origin.items[0].number + size.items[0].number <= mipDimension(texture, "width") &&
      origin.items[1].number + size.items[1].number <= mipDimension(texture, "height");
}
bool imageFilterStage(const Value& v) {
  const auto& source = v.get("source");
  const auto& dest = v.get("destination");
  const auto& filter = v.get("filter");
  const auto image = [](const Value& texture) {
    return !integerColorFormat(texture.get("format")) &&
        (!texture.has("swizzle") || validSwizzle(texture.get("swizzle"))) &&
        (texture.has("id") ? privateTexture(texture) && privateMipRange(texture) : renderTexture(texture));
  };
  if (!image(source) || !image(dest) || v.get("clamp").kind != PEACH_SERVICE_BOOLEAN || !object(filter)) return false;
  if (v.has("offset")) {
    const auto& off = v.get("offset");
    if (!tuple(off, 2) || !boundedInteger(off.items[0], -1000000000, 1000000000) ||
        !boundedInteger(off.items[1], -1000000000, 1000000000)) return false;
  }
  if (v.has("clipRect") &&
      !scissorRect(v.get("clipRect"), mipDimension(dest, "width"), mipDimension(dest, "height")))
    return false;
  if (oneOf(filter.get("kind"), {"gaussian"}))
    return number(filter.get("sigma")) && filter.get("sigma").number >= 0;
  if (oneOf(filter.get("kind"), {"box", "tent"})) {
    const auto& k = filter.get("kernel");
    return tuple(k, 2) && boundedInteger(k.items[0], 1, 4095) && boundedInteger(k.items[1], 1, 4095) &&
        (static_cast<int>(k.items[0].number) & 1) == 1 && (static_cast<int>(k.items[1].number) & 1) == 1;
  }
  const auto pair = [](const Value& value) {
    return tuple(value, 2) && number(value.items[0]) && number(value.items[1]);
  };
  const bool lanczos = oneOf(filter.get("kind"), {"lanczos"});
  const bool bilinear = oneOf(filter.get("kind"), {"bilinear"});
  if (filter.has("averageNeighbors") && (!bilinear || !isTrue(filter.get("averageNeighbors")))) return false;
  if (lanczos && v.has("offset")) return false;
  return (lanczos || bilinear) && pair(filter.get("scale")) &&
      filter.get("scale").items[0].number > 0 && filter.get("scale").items[1].number > 0 &&
      pair(filter.get("translation"));
}
bool stageInBuffer(const Value& v) {
  if (!object(v)) return false;
  if (v.has("renderBuffer")) {
    return boundedInteger(v.get("renderBuffer"), 0, 65535) &&
        (!v.has("offset") || (boundedInteger(v.get("offset"), 0, kMaxMetalResourceBytes) &&
                              (static_cast<uint64_t>(v.get("offset").number) & 3u) == 0)) &&
        (!v.has("size") || positive(v.get("size")));
  }
  return binaryPayload(v.get("bytes")) && binaryByteLength(v.get("bytes")) <= kMaxMetalResourceBytes;
}
bool computeStage(const Value& v, double limit, size_t renderTextures = 0, bool allowIndirect = false) {
  const bool indirect = v.has("indirect");
  return positive(v.get("id")) && text(v.get("function")) && !v.get("function").text.empty() &&
      bindings(v, limit, renderTextures) && dimensions(v.get("threadgroup")) &&
      (!v.has("stageIn") || stageInBuffer(v.get("stageIn"))) &&
      (indirect ? (allowIndirect && !v.has("threads") && indirectArgs(v.get("indirect"), 12))
                : dimensions(v.get("threads")));
}
bool renderStages(const Value& v, bool sequence, double limit, size_t renderTextures, bool binary, double payload) {
  if (v.kind != PEACH_SERVICE_ARRAY || v.items.size() < (sequence ? 1 : 2) ||
      v.items.size() > 65536) return false;
  struct Attachment {
    double width, height;
    std::string format;
    double privateId;
    const Value* directWriter = nullptr;
  };
  std::map<double, Attachment> attachments;
  MetalReadbackBudget readback{binary};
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
        const auto size = binaryByteLength(texture.get("bytes"));
        const auto prior = attachments.find(id);
        if (prior != attachments.end()) {
          if (prior->second.format != format || size) return false;
        } else {
          if (!size) return false;
          readback.add(size);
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
      if (!privateTexture(tex, true) || !privateMipRange(tex) ||
          !tex.has("mipLevelCount") || tex.get("mipLevelCount").number <= 1 ||
          (tex.has("mipLevel") && tex.get("mipLevel").number != 0) ||
          depthStencilFormat(tex.get("format")) || integerColorFormat(tex.get("format")) ||
          (tex.has("depthLayer") && tex.get("depthLayer").items[0].number != 0)) return false;
      hasStandaloneStage = true;
    } else if (sequence && (blit || copyToBuffer || filter || oneOf(stage.get("type"), {"coreImage"}))) {
      const auto& inputs = stage.get("inputs");
      const auto& dest = stage.get("destination");
      if (!copyToBuffer && !filter && !renderTexture(dest, blit)) return false;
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
        if (blit) {
          const auto& srcFmt = source.get("format");
          const auto& dstFmt = dest.get("format");
          if (stage.has("aspect")) {
            const auto& aspect = stage.get("aspect");
            if ((srcFmt.text != "depth32float-stencil8" && dstFmt.text != "depth32float-stencil8") ||
                !validAspect(srcFmt, aspect) || !validAspect(dstFmt, aspect)) return false;
          } else if (srcFmt.text != dstFmt.text && !(rgba8OrBgra8Unorm(srcFmt) && rgba8OrBgra8Unorm(dstFmt))) return false;
          if ((source.has("attachment") && dest.has("attachment") &&
               source.get("attachment").same(dest.get("attachment"))) ||
              !blitRegion(dest, stage.get("destinationOrigin"), size)) return false;
        }
      } else if (filter) {
        if (!imageFilterStage(stage)) return false;
      } else {
        const auto& operation = stage.get("operation");
        if (!binaryPayload(operation) || operation.rawBytes().empty() || binaryByteLength(operation) > limit ||
            inputs.kind != PEACH_SERVICE_ARRAY || inputs.items.size() > 31) return false;
        payload += binaryByteLength(operation);
      }
      hasStandaloneStage = true;
      const auto agrees = [&](const Value& texture, const Attachment& prior) {
        return !prior.privateId && prior.width == texture.get("width").number &&
            prior.height == texture.get("height").number && prior.format == texture.get("format").text &&
            texture.get("bytes").rawBytes().empty();
      };
      const auto count = blit || copyToBuffer || filter ? 1 : inputs.items.size();
      for (size_t i = 0; i < count; ++i) {
        const auto& input = blit || copyToBuffer || filter ? stage.get("source") : inputs.items[i];
        if (!blit && !copyToBuffer && !filter && !renderTexture(input)) return false;
        if (input.has("id")) continue;
        if (!input.has("attachment")) {
          const auto size = textureBytes(input);
          if (!binaryMatchesSize(input.get("bytes"), size)) return false;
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
        readback.add(size[0].number * size[1].number * aspectTexelSize(srcFmt.text, aspect));
      } else if (!dest.has("id")) {
        if (!dest.has("attachment")) return false;
        const auto id = dest.get("attachment").number;
        const auto prior = attachments.find(id);
        if (prior != attachments.end()) {
          if (!agrees(dest, prior->second)) return false;
        } else {
          const auto size = textureBytes(dest);
          if (!binaryMatchesSize(dest.get("bytes"), size)) return false;
          payload += size;
          readback.add(size);
          attachments.emplace(id, Attachment{dest.get("width").number, dest.get("height").number,
              dest.get("format").text, 0});
        }
      }
    } else {
      const auto isMsaaOnly = [&](const Value& c) {
        return stage.has("samples") && c.has("privateMultisampleTexture") &&
            !c.has("privateTexture") && !c.has("attachment") && c.get("bytes").rawBytes().empty();
      };
      if (!renderPass(stage, limit, renderTextures, binary, payload) ||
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
        const auto size = binaryByteLength(color.get("bytes"));
        if (prior != attachments.end()) {
          const auto& old = prior->second;
          if (old.width != attachment.width || old.height != attachment.height ||
              old.format != attachment.format || old.privateId != attachment.privateId || size) return false;
        } else if (!attachment.privateId) {
          const auto expected = attachment.width * attachment.height * texelSize(attachment.format);
          if (size != (oneOf(color.get("load"), {"load"}) ? expected : 0)) return false;
          readback.add(expected);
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
              const auto size = binaryByteLength(texture.get("bytes"));
              const auto prior = attachments.find(id);
              if (prior != attachments.end()) {
                if (prior->second.directWriter == &stage || prior->second.privateId ||
                    prior->second.format != format || prior->second.width != texture.get("width").number ||
                    prior->second.height != texture.get("height").number || size) return false;
              } else {
                if (!size) return false;
                readback.add(size);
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
    }
    if (payload > limit || !readback.fits(limit)) return false;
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
  const bool binary = v.has("binaryReadback");
  if (binary && !isTrue(v.get("binaryReadback"))) return false;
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
        (v.get("opaque").kind == PEACH_SERVICE_BOOLEAN && (!v.has("layer") || validId(v.get("layer"))) &&
         (!v.has("blitMode") || boundedInteger(v.get("blitMode"), 0, 5))));
  }
  if (type == "realityFrame" || type == "realityPresent")
    return positive(v.get("view")) && positive(v.get("width")) && positive(v.get("height")) &&
        (type == "realityPresent" ? positive(v.get("id")) : positive(v.get("color")) && positive(v.get("depth")));
  if (type == "registerPrivateBuffer")
    return positive(v.get("length")) && (v.has("bytes")
        ? v.get("length").number <= limit && binaryPayload(v.get("bytes")) && bufferLength(v) == v.get("length").number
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
        if (entry.has("gpuAddress") && !gpuAddressPair(entry.get("gpuAddress"))) return false;
        if (entry.has("privateBuffer")) {
          if (!positive(entry.get("privateBuffer")) || entry.has("bytes") || entry.has("zeroFill")) return false;
          if (entry.has("dirty")) {
            if (!binaryPayload(entry.get("dirty"))) return false;
            remaining -= binaryByteLength(entry.get("dirty"));
          }
          if (entry.has("writable") && !isTrue(entry.get("writable"))) return false;
          if (entry.has("readbackOffset") && !nonnegative(entry.get("readbackOffset"))) return false;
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
          const auto& format = entry.get("format");
          if (!boundedInteger(entry.get("sampledTexture"), 1, INT32_MAX) ||
              entry.keys.size() != (entry.has("format") ? 3 : 2) ||
              (entry.has("format") && !sampledColorFormat(format) &&
               !(text(format) && metalTexelLayout(format.text).compressed()))) return false;
          continue;
        }
        if (!texture(entry, remaining) ||
            entry.has("attachment") || entry.has("privateTexture") || entry.has("renderTexture")) return false;
        payload += binaryByteLength(entry.get("bytes"));
      }
    }
    const auto count = textures.items.size();
    if (type == "render") {
      return renderPass(v, remaining, count, binary, payload, true) && payload <= remaining;
    }
    const bool sequence = type == "renderSequence";
    return renderStages(v.get(sequence ? "stages" : "passes"), sequence, remaining, count, binary, payload);
  }
  if (type == "privateTextureRegion") {
    if (v.has("readMipmaps")) return isTrue(v.get("readMipmaps")) && v.keys.size() == (binary ? 4 : 3) &&
        boundedInteger(v.get("id"), 1, INT32_MAX);
    const auto& region = v.get("region");
    const auto& fmt = v.get("format");
    if (!privateTexture(v, true) || !privateMipRange(v)) return false;
    if (fmt.text == "depth32float-stencil8" && !v.has("aspect")) return false;
    if (v.has("aspect") && !validAspect(fmt, v.get("aspect"))) return false;
    if (!scissorRect(region, mipDimension(v, "width"), mipDimension(v, "height")) ||
        !positive(region.items[2]) || !positive(region.items[3])) return false;
    const auto aspect = v.has("aspect") ? std::string_view(v.get("aspect").text) : std::string_view{};
    const auto size = region.items[2].number * region.items[3].number * aspectTexelSize(fmt.text, aspect);
    const auto& bytes = v.get("bytes");
    if (v.has("bytes")) return size <= limit && binaryPayload(bytes) && binaryMatchesSize(bytes, size);
    MetalReadbackBudget readback{binary};
    readback.add(size);
    return readback.fits(limit);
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
WireResult success(Value result) {
  auto reply = Value::object();
  reply.set("ok", true).set("result", std::move(result));
  return {std::move(reply)};
}
WireResult response(const Value& v) {
  if (!object(v)) return {{}, "Malformed Metal host response"};
  const auto& ok = v.get("ok");
  if (ok.kind == PEACH_SERVICE_BOOLEAN && !ok.truthy() && text(v.get("domain")) && safe(v.get("code")) && text(v.get("error"))) return {record({{"ok", false}, {"domain", v.get("domain")}, {"code", v.get("code")}, {"error", v.get("error")}})};
  if (ok.kind != PEACH_SERVICE_BOOLEAN || !ok.truthy() || !v.has("result")) return {{}, "Malformed Metal host response"};
  const auto& result = v.get("result");
  if (!object(result)) return {{}, "Malformed Metal host result"};
  const auto& kind = result.get("kind");
  if (!text(kind)) return {{}, "Malformed Metal host result"};
  if (result.has("colorFormat") && !colorFormat(result.get("colorFormat"))) return {{}, "Malformed Metal render color format"};
  auto ready = Value::object();
  ready.set("kind", kind);
  if (kind.text == "released") return success(std::move(ready));
  if (oneOf(kind, {"privateTexture", "presented"}) && positive(result["id"])) {
    ready.set("id", result["id"]);
    return success(std::move(ready));
  }
  if (result.has("attachmentConfigApplied") && !isTrue(result.get("attachmentConfigApplied")))
    return {{}, "Malformed Metal attachment configuration acknowledgement"};
  if (kind.text == "library" || kind.text == "pipeline") {
    const bool library = kind.text == "library";
    if (library && (!positive(result["id"]) || !result.has("functions"))) return {{}, "Malformed Metal host result"};
    if (library || result.has("functions")) {
      if (!validMetalReflection(result, false)) return {{}, kMalformedMetalMetadata};
      ready.set("functions", result["functions"]);
      if (library) {
        ready.set("id", result["id"]);
        return success(std::move(ready));
      }
      if (result.has("bindings")) ready.set("bindings", result["bindings"]);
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
    if (result.has("bdaAccess")) {
      if (!oneOf(result.get("bdaAccess"), {"none", "read", "write"}))
        return {{}, "Malformed Metal BDA access mode"};
      ready.set("bdaAccess", result.get("bdaAccess"));
    }
    if (result.has("blendApplied")) {
      if (!isTrue(result.get("blendApplied"))) return {{}, "Malformed Metal blend acknowledgement"};
      ready.set("blendApplied", result.get("blendApplied"));
    }
    return success(std::move(ready));
  }
  const auto& buffers = result.get("buffers");
  const auto& textures = result.get("textures");
  const auto responseResource = [](const Value& item) {
    return hole(item) || (indexedBytes(item) && item.get("index").number < 65536);
  };
  const auto responseTexture = [](const Value& item) { return hole(item) || indexedBytes(item); };
  if (oneOf(kind, {"completed"}) && buffers.kind == PEACH_SERVICE_ARRAY && std::all_of(buffers.items.begin(), buffers.items.end(), responseResource) && (!result.has("textures") || (textures.kind == PEACH_SERVICE_ARRAY && std::all_of(textures.items.begin(), textures.items.end(), responseTexture)))) {
    for (const auto key : {"scissorApplied", "rasterizationApplied", "pipelineSwitchApplied",
         "indexedDrawsApplied", "renderBatchApplied", "privateTexturesApplied", "coreImageStagesApplied", "blitStagesApplied", "imageFilterStagesApplied", "computeStagesApplied",
         "attachmentConfigApplied"}) {
      if (!result.has(key)) continue;
      const auto& applied = result.get(key);
      if (!isTrue(applied)) return {{}, "Malformed Metal command acknowledgement"};
      ready.set(key, applied);
    }
    if (result.has("colorFormat")) ready.set("colorFormat", result.get("colorFormat"));
    for (auto key : {"buffers", "textures"}) {
      if (!result.has(key)) continue;
      auto values = Value::array();
      for (const auto& item : result.get(key).items) values.items.push_back(hole(item) ? item : record({{"index", item.get("index")}, {"bytes", item.get("bytes")}}));
      ready.set(key, std::move(values));
    }
    return success(std::move(ready));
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
