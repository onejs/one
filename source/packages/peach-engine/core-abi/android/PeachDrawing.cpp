#include "PeachDrawing.h"
#include "../drawing/DrawingAPI.h"
#include "../native/JscApiLock.h"
#include "include/core/SkStream.h"
#include "include/ports/SkFontMgr_android_ndk.h"
#include "include/ports/SkFontScanner_FreeType.h"
#include <android/bitmap.h>
#include <android/log.h>

namespace peach::android {
namespace {
class DrawingInvoker final : public facebook::react::CallInvoker {
 public:
  DrawingInvoker(JscRuntime& runtime, Drawing::Post post)
    : runtime_(runtime), post_(std::move(post)) {}

  void invokeAsync(facebook::react::CallFunc&& call) noexcept override {
    post_([runtime = &runtime_, call = std::move(call)] { call(*runtime); });
  }

  void invokeSync(facebook::react::CallFunc&& call) override { call(runtime_); }

 private:
  JscRuntime& runtime_;
  Drawing::Post post_;
};

class DrawingContext final : public drawing::PlatformContext {
 public:
  DrawingContext(JscRuntime& runtime, const Drawing::Post& post, double density)
    : PlatformContext(std::make_shared<DrawingInvoker>(runtime, post), density),
      runtime_(runtime), post_(post),
      fonts_(SkFontMgr_New_AndroidNDK(true, SkFontScanner_Make_FreeType())) {}

  void runOnMainThread(std::function<void()> call) override { post_(std::move(call)); }

  void performStreamOperation(const std::string& uri,
      const std::function<void(std::unique_ptr<SkStreamAsset>)>& read) override {
    const auto handler = [&](const char* name, jsi::HostFunctionType call) {
      return jsi::Function::createFromHostFunction(runtime_,
        jsi::PropNameID::forAscii(runtime_, name), 1, std::move(call));
    };
    auto source = runtime_.global().getPropertyAsFunction(runtime_, "fetch")
      .call(runtime_, jsi::String::createFromUtf8(runtime_, uri)).asObject(runtime_);
    auto bytes = source.getPropertyAsFunction(runtime_, "then").callWithThis(runtime_, source,
      handler("drawingResponseBytes", [](jsi::Runtime& rt, const jsi::Value&,
          const jsi::Value* args, size_t) {
        auto response = args[0].asObject(rt);
        if (!response.getProperty(rt, "ok").getBool()) return jsi::Value::null();
        return response.getPropertyAsFunction(rt, "arrayBuffer").callWithThis(rt, response);
      })).asObject(runtime_);
    bytes.getPropertyAsFunction(runtime_, "then").callWithThis(runtime_, bytes,
      handler("drawingReadBytes", [read](jsi::Runtime& rt, const jsi::Value&,
          const jsi::Value* args, size_t) {
        sk_sp<SkData> data = SkData::MakeEmpty();
        if (args[0].isObject()) {
          auto buffer = args[0].asObject(rt).getArrayBuffer(rt);
          data = SkData::MakeWithCopy(buffer.data(rt), buffer.size(rt));
        }
        read(SkMemoryStream::Make(std::move(data)));
        return jsi::Value::undefined();
      }),
      handler("drawingReadFailed", [read](jsi::Runtime&, const jsi::Value&,
          const jsi::Value*, size_t) {
        read(SkMemoryStream::Make(SkData::MakeEmpty()));
        return jsi::Value::undefined();
      }));
  }

  sk_sp<SkFontMgr> createFontMgr() override { return fonts_; }

  std::string resolveFontFamily(const std::string& family) override {
    if (family == "System" || family == "system") return "sans-serif";
    if (family == "SystemCondensed" || family == "system-condensed") return "sans-serif-condensed";
    return family;
  }

  sk_sp<SkTypeface> systemTypeface(double, double weight, bool italic) override {
    auto face = fonts_->matchFamilyStyle("sans-serif", SkFontStyle(
        static_cast<int>(weight), SkFontStyle::kNormal_Width,
        italic ? SkFontStyle::kItalic_Slant : SkFontStyle::kUpright_Slant));
    if (!face) throw std::runtime_error("Skia could not resolve the Android system font");
    return face;
  }

 private:
  JscRuntime& runtime_;
  Drawing::Post post_;
  sk_sp<SkFontMgr> fonts_;
};
}

Drawing::Drawing(JSGlobalContextRef context, Post post)
  : runtime_(context), post_([context, post = std::move(post)](std::function<void()> call) {
      post([context, call = std::move(call)] {
        try {
          peach::JscApiLock lock(context);
          call();
        } catch (const std::exception& error) {
          __android_log_write(ANDROID_LOG_ERROR, "One", error.what());
        }
      });
    }) {}

JSValueRef Drawing::api(double density) {
  jsi::Value api(drawing::drawingAPI(runtime_,
      std::make_shared<DrawingContext>(runtime_, post_, density)));
  return runtime_.ref(api);
}

void Drawing::picture(peach_node node, JSValueRef value) {
  const auto target = views.find(node);
  if (target == views.end())
    throw std::invalid_argument("drawing picture requires a mounted drawing view");
  target->second = RNSkia::JsiSkPicture::fromValue(runtime_, runtime_.value(value));
}

bool Drawing::raster(JNIEnv* env, peach_node node, jobject bitmap, float density) const {
  const auto target = views.find(node);
  if (target == views.end() || !target->second) return false;
  AndroidBitmapInfo bitmapInfo{};
  void* pixels = nullptr;
  if (AndroidBitmap_getInfo(env, bitmap, &bitmapInfo) != ANDROID_BITMAP_RESULT_SUCCESS ||
      AndroidBitmap_lockPixels(env, bitmap, &pixels) != ANDROID_BITMAP_RESULT_SUCCESS) return false;
  const auto info = SkImageInfo::Make(bitmapInfo.width, bitmapInfo.height, kRGBA_8888_SkColorType,
      kPremul_SkAlphaType, SkColorSpace::MakeSRGB());
  auto surface = SkSurfaces::WrapPixels(info, pixels, bitmapInfo.stride);
  if (surface) {
    auto* canvas = surface->getCanvas();
    canvas->clear(SK_ColorTRANSPARENT);
    canvas->scale(density, density);
    canvas->drawPicture(target->second);
  }
  const bool rendered = bool(surface);
  surface.reset();
  AndroidBitmap_unlockPixels(env, bitmap);
  return rendered;
}
}
