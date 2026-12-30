#import "PeachDrawing.h"
#if TARGET_OS_OSX
#import "../macos/PeachMacText.h"
#else
#import "../ios/PeachContainer.h"
#endif
#import <CoreText/CoreText.h>
#include "../native/PeachModuleRegistry.h"
#include "../drawing/DrawingAPI.h"
#include "include/core/SkStream.h"
#include "include/ports/SkFontMgr_mac_ct.h"
#include "include/ports/SkTypeface_mac.h"
#include <algorithm>
#include <list>
#include <memory>
#include <stdexcept>

namespace peach {
namespace {
using namespace RNSkia;
namespace jsi = facebook::jsi;

class DrawingContext final : public drawing::PlatformContext {
public:
  DrawingContext(std::shared_ptr<facebook::react::CallInvoker> invoker, double scale)
    : PlatformContext(std::move(invoker), scale) {}

  void runOnMainThread(std::function<void()> run) override {
    dispatch_async(dispatch_get_main_queue(), ^{ run(); });
  }
  void performStreamOperation(const std::string& uri,
    const std::function<void(std::unique_ptr<SkStreamAsset>)>& read) override {
    const auto address = uri;
    const auto complete = read;
    dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), ^{
      NSURL* url = [NSURL URLWithString:[NSString stringWithUTF8String:address.c_str()]];
      NSData* data = [NSData dataWithContentsOfURL:url];
      complete(SkMemoryStream::Make(SkData::MakeWithCopy(data.bytes, data.length)));
    });
  }
  sk_sp<SkFontMgr> createFontMgr() override { return SkFontMgr_New_CoreText(nullptr); }
  std::string resolveFontFamily(const std::string& family) override {
    if (family == "System" || family == "system" || family == "sans-serif" ||
        family == "SystemCondensed" || family == "system-condensed") return ".AppleSystemUIFont";
    if (family == "serif") return "Times New Roman";
    if (family == "monospace") return "Courier New";
    return family;
  }

  sk_sp<SkTypeface> systemTypeface(double size, double weight, bool italic) override {
    auto entry = std::find_if(systemFaces_.begin(), systemFaces_.end(), [&](const auto& face) {
      return face.size == size && face.weight == weight && face.italic == italic;
    });
    if (entry != systemFaces_.end()) {
      systemFaces_.splice(systemFaces_.begin(), systemFaces_, entry);
      return systemFaces_.front().face;
    }
#if TARGET_OS_OSX
    NSFont* font = [NSFont systemFontOfSize:size weight:PeachMacFontWeight(static_cast<uint32_t>(weight))];
    if (italic) font = [NSFontManager.sharedFontManager convertFont:font toHaveTrait:NSItalicFontMask];
#else
    UIFont* font = [UIFont systemFontOfSize:size weight:PeachFontWeight(static_cast<uint32_t>(weight))];
    if (italic) {
      UIFontDescriptor* descriptor = [font.fontDescriptor fontDescriptorWithSymbolicTraits:
        font.fontDescriptor.symbolicTraits | UIFontDescriptorTraitItalic];
      if (!descriptor) throw std::runtime_error("UIKit could not resolve the italic system font");
      font = [UIFont fontWithDescriptor:descriptor size:size];
    }
#endif
    auto face = SkMakeTypefaceFromCTFont((__bridge CTFontRef)font);
    if (!face) throw std::runtime_error("Skia could not retain the system font");
    systemFaces_.push_front({size, weight, italic, face});
    if (systemFaces_.size() > 64) systemFaces_.pop_back();
    return face;
  }

private:
  struct SystemFace { double size; double weight; bool italic; sk_sp<SkTypeface> face; };
  std::list<SystemFace> systemFaces_;
};
}

facebook::jsi::Object drawingAPI(facebook::jsi::Runtime& runtime, double scale,
    std::function<sk_sp<SkFontMgr>()> appFonts) {
  auto context = std::make_shared<DrawingContext>(nativeCallInvoker(runtime), scale);
  context->appFonts = std::move(appFonts);
  return drawing::drawingAPI(runtime, context);
}
}
