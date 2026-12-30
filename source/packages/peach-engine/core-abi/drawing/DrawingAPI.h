#pragma once

#include "api/JsiSkColor.h"
#include "api/JsiSkDataFactory.h"
#include "api/JsiSkFontMgrFactory.h"
#include "api/JsiSkImageFactory.h"
#include "api/JsiSkImageFilterFactory.h"
#include "api/JsiSkMaskFilterFactory.h"
#include "api/JsiSkMatrix.h"
#include "api/JsiSkPaint.h"
#include "api/JsiSkParagraphBuilder.h"
#include "api/JsiSkPathBuilderFactory.h"
#include "api/JsiSkPathEffectFactory.h"
#include "api/JsiSkPathFactory.h"
#include "api/JsiSkPictureRecorder.h"
#include "api/JsiSkPoint.h"
#include "api/JsiSkRRect.h"
#include "api/JsiSkRect.h"
#include "api/JsiSkRuntimeEffectFactory.h"
#include "api/JsiSkShaderFactory.h"
#include "api/JsiSkSurfaceFactory.h"
#include "api/JsiSkTypeface.h"
#include "api/JsiSkTypefaceFactory.h"
#include "api/JsiSkTypefaceFontProviderFactory.h"
#include "include/core/SkColorSpace.h"
#include <cmath>
#include <functional>
#include <stdexcept>

namespace peach::drawing {
using namespace RNSkia;
namespace jsi = facebook::jsi;

constexpr int maxPixels = 16 * 1024 * 1024;

class PlatformContext : public RNSkPlatformContext {
public:
  using RNSkPlatformContext::RNSkPlatformContext;

  void raiseError(const std::exception& error) override { throw std::runtime_error(error.what()); }

  sk_sp<SkSurface> makeOffscreenSurface(int width, int height, bool p3) override {
    if (width <= 0 || height <= 0 || double(width) * height > maxPixels) return nullptr;
    auto colors = p3 ? SkColorSpace::MakeRGB(SkNamedTransferFn::kSRGB,
      SkNamedGamut::kDisplayP3) : SkColorSpace::MakeSRGB();
    return SkSurfaces::Raster(SkImageInfo::MakeN32Premul(width, height, std::move(colors)));
  }

  virtual sk_sp<SkTypeface> systemTypeface(double size, double weight, bool italic) = 0;

  // the fonts the app brings, looked up before the system's
  std::function<sk_sp<SkFontMgr>()> appFonts;
};

class ParagraphBuilderFactory : public JsiSkNativeObject<ParagraphBuilderFactory> {
public:
  static constexpr const char* CLASS_NAME = "ParagraphBuilderFactory";

  explicit ParagraphBuilderFactory(std::shared_ptr<PlatformContext> context)
    : JsiSkNativeObject<ParagraphBuilderFactory>(context), context_(std::move(context)) {}

  std::shared_ptr<JsiSkParagraphBuilder> Make(JsiOptional<para::ParagraphStyle> style) {
    return std::make_shared<JsiSkParagraphBuilder>(context_,
      style.has_value() ? *style : para::ParagraphStyle(), context_->appFonts());
  }

  static void definePrototype(jsi::Runtime& runtime, jsi::Object& prototype) {
    installMethod(runtime, prototype, "Make", &ParagraphBuilderFactory::Make);
  }

  size_t getMemoryPressure() override { return kMinMemoryPressure; }

private:
  std::shared_ptr<PlatformContext> context_;
};

inline jsi::Object drawingAPI(jsi::Runtime& runtime, const std::shared_ptr<PlatformContext>& context) {
  jsi::Object api(runtime);
  const auto addFactory = [&]<typename Factory>(const char* name) {
    api.setProperty(runtime, name, makeJsiObject(runtime, std::make_shared<Factory>(context)));
  };
  const auto addConstructor = [&](const char* name, unsigned length, jsi::HostFunctionType create) {
    api.setProperty(runtime, name, jsi::Function::createFromHostFunction(
      runtime, jsi::PropNameID::forAscii(runtime, name), length, std::move(create)));
  };
  addFactory.operator()<JsiSkDataFactory>("Data");
  addFactory.operator()<JsiSkFontMgrFactory>("FontMgr");
  addFactory.operator()<JsiSkImageFactory>("Image");
  addFactory.operator()<JsiSkImageFilterFactory>("ImageFilter");
  addFactory.operator()<JsiSkMaskFilterFactory>("MaskFilter");
  addFactory.operator()<ParagraphBuilderFactory>("ParagraphBuilder");
  addFactory.operator()<JsiSkPathFactory>("Path");
  addFactory.operator()<JsiSkPathBuilderFactory>("PathBuilder");
  addFactory.operator()<JsiSkPathEffectFactory>("PathEffect");
  addFactory.operator()<JsiSkRuntimeEffectFactory>("RuntimeEffect");
  addFactory.operator()<JsiSkShaderFactory>("Shader");
  addFactory.operator()<JsiSkSurfaceFactory>("Surface");
  addFactory.operator()<JsiSkTypefaceFactory>("Typeface");
  addFactory.operator()<JsiSkTypefaceFontProviderFactory>("TypefaceFontProvider");
  addConstructor("Color", 1, JsiSkColor::createCtor());
  addConstructor("Matrix", 1, JsiSkMatrix::createCtor(context));
  addConstructor("Paint", 0, JsiSkPaint::createCtor(context));
  addConstructor("PictureRecorder", 0, JsiSkPictureRecorder::createCtor(context));
  addConstructor("Point", 2, JsiSkPoint::createCtor(context));
  addConstructor("RRectXY", 3, JsiSkRRect::createCtor(context));
  addConstructor("XYWHRect", 4, JsiSkRect::createCtor(context));
  addConstructor("makeSystemTypeface", 3,
    [context](jsi::Runtime& rt, const jsi::Value&, const jsi::Value* args, size_t count) -> jsi::Value {
      if (count != 3 || !args[0].isNumber() || !args[1].isNumber() || !args[2].isBool())
        throw jsi::JSError(rt, "system font requires a size, weight and italic flag");
      const auto size = args[0].asNumber(), weight = args[1].asNumber();
      if (!std::isfinite(size) || size <= 0 || !std::isfinite(weight) ||
          weight < 100 || weight > 900 || std::fmod(weight, 100) != 0)
        throw jsi::JSError(rt, "system font requires a positive size and a weight from 100 to 900");
      return JsiSkTypeface::create(rt, std::make_shared<JsiSkTypeface>(context,
        context->systemTypeface(size, weight, args[2].getBool())));
    });
  return api;
}

}
