#pragma once

#include "jsc.h"
#include "include/codec/SkCodec.h"
#include "include/core/SkData.h"
#include <array>
#include <utility>

namespace peach::world::jsc {

// __peachDecodeWorldImage(bytes): an encoded image as {width, height, data} in unpremultiplied rgba rows
inline JSValueRef decodeImage(JSContextRef context, JSObjectRef, JSObjectRef, size_t count,
    const JSValueRef args[], JSValueRef* exception) {
  if (count != 1 || JSValueGetTypedArrayType(context, args[0], exception) != kJSTypedArrayTypeUint8Array)
    return failure(context, exception, PEACH_E_INVALID);
  const auto array = JSValueToObject(context, args[0], exception);
  const size_t length = JSObjectGetTypedArrayByteLength(context, array, exception);
  const size_t offset = JSObjectGetTypedArrayByteOffset(context, array, exception);
  const auto* bytes = static_cast<const uint8_t*>(JSObjectGetTypedArrayBytesPtr(context, array, exception));
  if (!bytes || !length) return failure(context, exception, PEACH_E_INVALID);
  const auto codec = SkCodec::MakeFromData(SkData::MakeWithoutCopy(bytes + offset, length));
  if (!codec) return failure(context, exception, PEACH_E_INVALID);
  const auto info = codec->getInfo().makeColorType(kRGBA_8888_SkColorType)
      .makeAlphaType(kUnpremul_SkAlphaType).makeColorSpace(nullptr);
  auto data = JSObjectMakeTypedArray(context, kJSTypedArrayTypeUint8Array, info.computeMinByteSize(), exception);
  if (!data) return JSValueMakeUndefined(context);
  void* pixels = JSObjectGetTypedArrayBytesPtr(context, data, exception);
  if (!pixels || codec->getPixels(info, pixels, info.minRowBytes()) != SkCodec::kSuccess)
    return failure(context, exception, PEACH_E_INVALID);
  JSObjectRef image = JSObjectMake(context, nullptr, nullptr);
  for (const auto& [name, value] : std::array<std::pair<const char*, JSValueRef>, 3>{{
      {"width", JSValueMakeNumber(context, info.width())},
      {"height", JSValueMakeNumber(context, info.height())}, {"data", data},
    }}) {
    const auto key = JSStringCreateWithUTF8CString(name);
    JSObjectSetProperty(context, image, key, value, kJSPropertyAttributeNone, exception);
    JSStringRelease(key);
  }
  return image;
}

}
