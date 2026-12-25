#include "ktx2.h"

#include <JavaScriptCore/JavaScript.h>

namespace {
JSValueRef error(JSContextRef ctx, JSValueRef* exception, const char* text) {
  const auto message = JSStringCreateWithUTF8CString(text);
  const auto arg = JSValueMakeString(ctx, message);
  JSStringRelease(message);
  *exception = JSObjectMakeError(ctx, 1, &arg, nullptr);
  return JSValueMakeUndefined(ctx);
}

void set(JSContextRef ctx, JSObjectRef object, const char* name, JSValueRef value, JSValueRef* exception) {
  const auto key = JSStringCreateWithUTF8CString(name);
  JSObjectSetProperty(ctx, object, key, value, kJSPropertyAttributeNone, exception);
  JSStringRelease(key);
}
}

// __peachTranscodeKtx2(bytes, astc): {width, height, faces, levels}, each level a Uint8Array of every face's blocks
extern "C" __attribute__((visibility("default"))) JSValueRef one_game_transcode_ktx2(JSContextRef ctx,
    JSObjectRef, JSObjectRef, size_t count, const JSValueRef args[], JSValueRef* exception) {
  if (count != 2 || JSValueGetTypedArrayType(ctx, args[0], nullptr) != kJSTypedArrayTypeUint8Array)
    return error(ctx, exception, "a KTX2 file has to be a Uint8Array");
  const auto array = JSValueToObject(ctx, args[0], nullptr);
  const auto* data = static_cast<const uint8_t*>(JSObjectGetTypedArrayBytesPtr(ctx, array, nullptr)) +
      JSObjectGetTypedArrayByteOffset(ctx, array, nullptr);
  const bool astc = JSValueToBoolean(ctx, args[1]);
  const auto* head = ktx2_open(data, uint32_t(JSObjectGetTypedArrayByteLength(ctx, array, nullptr)));
  if (!head) return JSValueMakeNull(ctx);
  const auto [width, height, levels, faces] = *reinterpret_cast<const uint32_t(*)[4]>(head);
  const auto image = JSObjectMake(ctx, nullptr, nullptr);
  const auto list = JSObjectMakeArray(ctx, 0, nullptr, exception);
  for (uint32_t level = 0; level < levels; ++level) {
    const auto across = ((width >> level ? width >> level : 1) + 3) / 4;
    const auto down = ((height >> level ? height >> level : 1) + 3) / 4;
    const uint32_t blocks = across * down;
    const auto out = JSObjectMakeTypedArray(ctx, kJSTypedArrayTypeUint8Array, size_t(blocks) * 16 * faces, exception);
    auto* bytes = out ? static_cast<uint8_t*>(JSObjectGetTypedArrayBytesPtr(ctx, out, exception)) : nullptr;
    for (uint32_t face = 0; face < faces; ++face)
      if (!bytes || !ktx2_level(level, face, astc, bytes + size_t(face) * blocks * 16, blocks)) {
        ktx2_close();
        return error(ctx, exception, "a KTX2 file holds damaged Basis Universal data");
      }
    JSObjectSetPropertyAtIndex(ctx, list, level, out, exception);
  }
  ktx2_close();
  set(ctx, image, "width", JSValueMakeNumber(ctx, width), exception);
  set(ctx, image, "height", JSValueMakeNumber(ctx, height), exception);
  set(ctx, image, "faces", JSValueMakeNumber(ctx, faces), exception);
  set(ctx, image, "levels", list, exception);
  return image;
}
