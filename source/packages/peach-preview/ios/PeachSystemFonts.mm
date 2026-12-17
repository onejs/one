#import <UIKit/UIKit.h>
#import <CoreText/CoreText.h>
#import <NitroModules/HybridObject.hpp>
#import <NitroModules/HybridObjectRegistry.hpp>
#include "api/JsiSkTypeface.h"
#include "include/ports/SkTypeface_mac.h"
#include <cmath>
#include <list>
#include <stdexcept>

namespace {
namespace jsi = facebook::jsi;
using margelo::nitro::HybridObject;
using margelo::nitro::Prototype;

// typeface operations in the installed rn-skia wrapper use only the sk_sp.
// keep the compatible seed alive to retain its platform context, without
// reaching through its protected context or caching any runtime's jsi values.
// Skia 2.14 stores that wrapper as NativeState, and dispose() calls this
// override once to drop both the face and the seed.
class SystemTypeface final : public RNSkia::JsiSkTypeface {
 public:
  SystemTypeface(std::shared_ptr<RNSkia::JsiSkTypeface> seed, sk_sp<SkTypeface> face)
      : JsiSkTypeface(nullptr, std::move(face)), seed_(std::move(seed)) {}
 protected:
  void releaseResources() override {
    JsiSkTypeface::releaseResources();
    seed_.reset();
  }
 private:
  std::shared_ptr<RNSkia::JsiSkTypeface> seed_;
};

class PeachSystemFonts final : public HybridObject {
 public:
  PeachSystemFonts() : HybridObject("PeachSystemFonts") {}
  void dispose() override { faces_.clear(); }
  double cacheSize() { return faces_.size(); }
 protected:
  void loadHybridMethods() override {
    HybridObject::loadHybridMethods();
    registerHybrids(this, [](Prototype& prototype) {
      prototype.registerRawHybridMethod("createTypeface", 4, &PeachSystemFonts::createTypeface);
      prototype.registerHybridGetter("cacheSize", &PeachSystemFonts::cacheSize);
    });
  }
 private:
  struct Entry { double size; int weight; bool italic; sk_sp<SkTypeface> face; };
  std::list<Entry> faces_;
  // the originating runtime is the owner. react native runs discrete-event
  // work on the main thread while it holds that runtime's lock, so the thread
  // changes while access stays serialized.
  jsi::Runtime* runtime_ = nullptr;

  jsi::Value createTypeface(jsi::Runtime& runtime, const jsi::Value&,
                           const jsi::Value* args, size_t count) {
    if (runtime_ && runtime_ != &runtime)
      throw jsi::JSError(runtime, "system fonts must stay on their originating runtime");
    if (count != 4 || !args[0].isObject() || !args[1].isNumber() ||
        !args[2].isNumber() || !args[3].isBool())
      throw jsi::JSError(runtime, "system fonts require a live Skia typeface, size, weight and italic flag");
    auto object = args[0].asObject(runtime);
    auto seed = RNSkia::tryGetJsiObject<RNSkia::JsiSkTypeface>(runtime, object);
    if (!seed)
      throw jsi::JSError(runtime, "system fonts require the installed Skia typeface host object");
    // a disposed NativeObject throws instead of returning an empty sk_sp.
    sk_sp<SkTypeface> seedFace;
    try {
      seedFace = seed->getObject();
    } catch (const std::runtime_error&) {
      seedFace.reset();
    }
    if (!seedFace) throw jsi::JSError(runtime, "system fonts require a live typeface");
    const double size = args[1].asNumber();
    const double weight = args[2].asNumber();
    if (!std::isfinite(size) || size <= 0 || !std::isfinite(weight) ||
        weight < 100 || weight > 900 || std::fmod(weight, 100) != 0)
      throw jsi::JSError(runtime, "system font size must be finite and positive; weight must be 100 through 900");
    runtime_ = &runtime;
    const bool italic = args[3].getBool();
    auto found = std::find_if(faces_.begin(), faces_.end(), [&](const Entry& entry) {
      return entry.size == size && entry.weight == weight && entry.italic == italic;
    });
    if (found == faces_.end()) {
      static const UIFontWeight weights[] = {UIFontWeightUltraLight, UIFontWeightThin,
        UIFontWeightLight, UIFontWeightRegular, UIFontWeightMedium, UIFontWeightSemibold,
        UIFontWeightBold, UIFontWeightHeavy, UIFontWeightBlack};
      @autoreleasepool {
        UIFont* font = [UIFont systemFontOfSize:size weight:weights[int(weight / 100) - 1]];
        if (italic) {
          UIFontDescriptor* descriptor = [font.fontDescriptor fontDescriptorWithSymbolicTraits:
            font.fontDescriptor.symbolicTraits | UIFontDescriptorTraitItalic];
          if (!descriptor) throw jsi::JSError(runtime, "UIKit could not resolve the italic system font");
          font = [UIFont fontWithDescriptor:descriptor size:size];
        }
        // the public bridge retains the exact ctfont optical instance. the
        // cache owns sk_sp references; the temporary UIFont owns its cf font.
        auto face = SkMakeTypefaceFromCTFont((__bridge CTFontRef)font);
        if (!face) throw jsi::JSError(runtime, "Skia could not retain the UIKit system font");
        faces_.push_front({size, int(weight), italic, std::move(face)});
      }
      if (faces_.size() > 64) faces_.pop_back();
    } else {
      faces_.splice(faces_.begin(), faces_, found);
    }
    auto wrapper = std::make_shared<SystemTypeface>(std::move(seed), faces_.front().face);
    // create() installs the Typeface prototype, native state and memory pressure.
    return RNSkia::JsiSkTypeface::create(runtime, std::move(wrapper));
  }
};
}

@interface PeachSystemFontsRegistration : NSObject
@end
@implementation PeachSystemFontsRegistration
+ (void)load {
  margelo::nitro::HybridObjectRegistry::registerHybridObjectConstructor(
    "PeachSystemFonts", []() -> std::shared_ptr<HybridObject> {
      return std::make_shared<PeachSystemFonts>();
    });
}
@end
