#pragma once

#include "include/core/SkCanvas.h"
#include "include/core/SkColorSpace.h"
#include "include/core/SkPixmap.h"
#include "include/core/SkSurface.h"
#include <android/bitmap.h>
#include <jni.h>

namespace peach::android {

template <typename Use>
bool withBitmapPixels(JNIEnv* env, jobject bitmap, Use use) {
  AndroidBitmapInfo info{};
  void* data = nullptr;
  if (AndroidBitmap_getInfo(env, bitmap, &info) != ANDROID_BITMAP_RESULT_SUCCESS ||
      info.format != ANDROID_BITMAP_FORMAT_RGBA_8888 ||
      AndroidBitmap_lockPixels(env, bitmap, &data) != ANDROID_BITMAP_RESULT_SUCCESS) return false;
  struct Unlock {
    JNIEnv* env;
    jobject bitmap;
    ~Unlock() { AndroidBitmap_unlockPixels(env, bitmap); }
  } unlock{env, bitmap};
  const auto image = SkImageInfo::Make(info.width, info.height, kRGBA_8888_SkColorType,
      kPremul_SkAlphaType, SkColorSpace::MakeSRGB());
  return use(SkPixmap(image, data, info.stride));
}

template <typename Draw>
bool drawBitmap(JNIEnv* env, jobject bitmap, Draw draw) {
  return withBitmapPixels(env, bitmap, [&](const SkPixmap& pixels) {
    auto surface = SkSurfaces::WrapPixels(pixels);
    if (!surface) return false;
    auto* canvas = surface->getCanvas();
    canvas->clear(SK_ColorTRANSPARENT);
    draw(canvas, pixels.dimensions());
    return true;
  });
}

}  // namespace peach::android
