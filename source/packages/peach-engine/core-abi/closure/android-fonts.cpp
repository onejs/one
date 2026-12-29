#include "android-text.h"

#include <android/asset_manager.h>
#include <android/font.h>
#include <android/font_matcher.h>

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>
#include <vector>

#include "include/core/SkData.h"
#include "include/core/SkFontMgr.h"
#include "include/core/SkFontScanner.h"
#include "include/core/SkStream.h"
#include "include/core/SkTypeface.h"
#include "include/ports/SkFontMgr_android_ndk.h"
#include "include/ports/SkFontScanner_FreeType.h"

namespace {
constexpr SkFourByteTag kWeight = SkSetFourByteTag('w', 'g', 'h', 't');
constexpr SkFourByteTag kItalic = SkSetFourByteTag('i', 't', 'a', 'l');

// android's own matcher names the font for a style or a character. skia's manager opens every
// system font to answer the same, 150 ms on a slow phone, so it only lists the families and
// serves one the matcher misses
class AndroidFonts final : public SkFontMgr {
 public:
  sk_sp<SkTypeface> face(const char* family, const SkFontStyle& style, const uint16_t* text,
                         uint32_t length, const std::string& locales) const {
    const std::unique_ptr<AFontMatcher, decltype(&AFontMatcher_destroy)> matcher(
        AFontMatcher_create(), AFontMatcher_destroy);
    AFontMatcher_setStyle(matcher.get(), static_cast<uint16_t>(std::clamp(style.weight(), 1, 1000)),
                          style.slant() != SkFontStyle::kUpright_Slant);
    if (!locales.empty()) AFontMatcher_setLocales(matcher.get(), locales.c_str());
    const std::unique_ptr<AFont, decltype(&AFont_close)> font(
        AFontMatcher_match(matcher.get(), family, text, length, nullptr), AFont_close);
    if (!font) return nullptr;
    std::map<uint32_t, float> axes;
    for (uint32_t i = 0; i < AFont_getAxisCount(font.get()); ++i)
      axes[AFont_getAxisTag(font.get(), i)] = AFont_getAxisValue(font.get(), i);
    // android 15 reports only the axes the system fixes
    axes.try_emplace(kWeight, AFont_getWeight(font.get()));
    if (AFont_isItalic(font.get())) axes.try_emplace(kItalic, 1);
    const int index = static_cast<int>(AFont_getCollectionIndex(font.get()));
    std::string path = AFont_getFontFilePath(font.get());
    const std::lock_guard lock(mutex_);
    auto& typeface = faces_[{path, index, axes}];
    if (!typeface) {
      auto stream = SkStream::MakeFromFile(path.c_str());
      if (!stream) return nullptr;
      std::vector<SkFontArguments::VariationPosition::Coordinate> position;
      for (const auto& [axis, value] : axes) position.push_back({axis, value});
      typeface = scanner_->MakeFromStream(std::move(stream), SkFontArguments()
          .setCollectionIndex(index)
          .setVariationDesignPosition({position.data(), static_cast<int>(position.size())}));
    }
    return typeface;
  }

 private:
  class Styles final : public SkFontStyleSet {
   public:
    Styles(sk_sp<const AndroidFonts> fonts, std::string family, int weight)
        : fonts_(std::move(fonts)), family_(std::move(family)), weight_(weight) {}
    int count() override { return 18; }
    void getStyle(int index, SkFontStyle* style, SkString* name) override {
      if (style) *style = at(index);
      if (name) name->reset();
    }
    sk_sp<SkTypeface> createTypeface(int index) override {
      return index < 0 || index >= count() ? nullptr : matchStyle(at(index));
    }
    sk_sp<SkTypeface> matchStyle(const SkFontStyle& style) override {
      return fonts_->styled(family_, weight_ ? SkFontStyle(weight_, style.width(), style.slant()) : style);
    }

   private:
    static SkFontStyle at(int index) {
      return SkFontStyle((index % 9 + 1) * 100, SkFontStyle::kNormal_Width,
                         index < 9 ? SkFontStyle::kUpright_Slant : SkFontStyle::kItalic_Slant);
    }
    sk_sp<const AndroidFonts> fonts_;
    std::string family_;
    int weight_;
  };

  sk_sp<SkTypeface> styled(const std::string& family, const SkFontStyle& style) const {
    static constexpr uint16_t letter = 'a';
    return face(family.c_str(), style, &letter, 1, {});
  }

  struct Family {
    std::string name;
    int weight = 0;
  };
  // the family the matcher answers for a css name, following the aliases the system declares
  std::optional<Family> known(const char* family) const {
    if (!family) return Family{"sans-serif"};
    Family match{lower(family)};
    if (match.name == "system-ui" || match.name == "roboto") match.name = "sans-serif";
    if (const auto at = declared().find("<alias name=\"" + match.name + '"'); at != std::string::npos) {
      const auto line = std::string_view(declared()).substr(at, declared().find('>', at) - at);
      const auto value = [&](std::string_view key) {
        const auto from = line.find(key);
        return from == line.npos ? std::string()
            : std::string(line.substr(from + key.size(), line.find('"', from + key.size()) - from - key.size()));
      };
      match = {value(" to=\""), std::atoi(value(" weight=\"").c_str())};
    }
    if (match.name == "sans-serif") return match;
    // the matcher answers a family it does not have with the device's default one
    static constexpr const char* nobody = "no such family";
    const auto regular = styled(match.name, SkFontStyle());
    return regular && regular != styled(nobody, SkFontStyle()) ? std::optional(std::move(match)) : std::nullopt;
  }
  // a family only skia's manager can find: one the matcher misses, or a font's own name
  static bool listed(const char* family) {
    const auto name = lower(family);
    if (declared().find("<family name=\"" + name + '"') != std::string::npos) return true;
    static const auto files = [] {
      std::vector<std::string> names;
      std::error_code failed;
      for (const auto& file : std::filesystem::directory_iterator("/system/fonts", failed)) {
        const auto path = lower(file.path().filename().string());
        names.push_back(path.substr(0, path.find_first_of("-.[_")));
      }
      return names;
    }();
    std::string file;
    std::copy_if(name.begin(), name.end(), std::back_inserter(file), [](char c) { return c != ' '; });
    return std::find(files.begin(), files.end(), file) != files.end();
  }
  static std::string lower(std::string text) {
    std::transform(text.begin(), text.end(), text.begin(), [](unsigned char c) { return std::tolower(c); });
    return text;
  }
  static const std::string& declared() {
    static const std::string fonts = [] {
      std::ifstream file("/system/etc/fonts.xml");
      return lower({std::istreambuf_iterator<char>(file), {}});
    }();
    return fonts;
  }
  const SkFontMgr& all() const {
    std::call_once(scanned_, [&] {
      all_ = SkFontMgr_New_AndroidNDK(true, SkFontScanner_Make_FreeType());
    });
    return *all_;
  }

  int onCountFamilies() const override { return all().countFamilies(); }
  void onGetFamilyName(int index, SkString* name) const override { all().getFamilyName(index, name); }
  sk_sp<SkFontStyleSet> onCreateStyleSet(int index) const override { return all().createStyleSet(index); }
  sk_sp<SkFontStyleSet> onMatchFamily(const char family[]) const override {
    if (auto match = known(family))
      return sk_make_sp<Styles>(sk_ref_sp(this), std::move(match->name), match->weight);
    return listed(family) ? all().matchFamily(family) : nullptr;
  }
  sk_sp<SkTypeface> onMatchFamilyStyle(const char family[], const SkFontStyle& style) const override {
    const auto styles = onMatchFamily(family);
    return styles ? styles->matchStyle(style) : nullptr;
  }
  sk_sp<SkTypeface> onMatchFamilyStyleCharacter(const char family[], const SkFontStyle& style,
      const char* bcp47[], int count, SkUnichar character) const override {
    std::string locales;
    for (int i = count; i > 0; --i) locales.append(locales.empty() ? "" : ",").append(bcp47[i - 1]);
    const auto units = character < 0x10000
        ? std::u16string{char16_t(character)}
        : std::u16string{char16_t(0xd7c0 + (character >> 10)), char16_t(0xdc00 + (character & 0x3ff))};
    const auto match = known(family);
    const auto typeface = face(match ? match->name.c_str() : "sans-serif", style,
        reinterpret_cast<const uint16_t*>(units.data()), uint32_t(units.size()), locales);
    return typeface && typeface->unicharToGlyph(character) ? typeface : nullptr;
  }
  sk_sp<SkTypeface> onMakeFromData(sk_sp<SkData> data, int index) const override {
    return onMakeFromStreamIndex(std::make_unique<SkMemoryStream>(std::move(data)), index);
  }
  sk_sp<SkTypeface> onMakeFromStreamIndex(std::unique_ptr<SkStreamAsset> stream, int index) const override {
    return scanner_->MakeFromStream(std::move(stream), SkFontArguments().setCollectionIndex(index));
  }
  sk_sp<SkTypeface> onMakeFromStreamArgs(std::unique_ptr<SkStreamAsset> stream,
      const SkFontArguments& args) const override {
    return scanner_->MakeFromStream(std::move(stream), args);
  }
  sk_sp<SkTypeface> onMakeFromFile(const char path[], int index) const override {
    auto stream = SkStream::MakeFromFile(path);
    return stream ? onMakeFromStreamIndex(std::move(stream), index) : nullptr;
  }
  sk_sp<SkTypeface> onLegacyMakeTypeface(const char family[], SkFontStyle style) const override {
    auto typeface = onMatchFamilyStyle(family, style);
    return typeface ? typeface : styled("sans-serif", style);
  }

  const std::unique_ptr<SkFontScanner> scanner_ = SkFontScanner_Make_FreeType();
  mutable std::mutex mutex_;
  mutable std::map<std::tuple<std::string, int, std::map<uint32_t, float>>, sk_sp<SkTypeface>> faces_;
  mutable std::once_flag scanned_;
  mutable sk_sp<SkFontMgr> all_;
};
}  // namespace

namespace peach_core_impl {
sk_sp<SkFontMgr> androidFonts() {
  static const sk_sp<SkFontMgr> fonts = sk_make_sp<AndroidFonts>();
  return fonts;
}

static AAssetManager* packageAssets = nullptr;
void useAndroidAssets(AAssetManager* assets) { packageAssets = assets; }
sk_sp<SkData> androidAsset(const std::string& path) {
  auto* asset = AAssetManager_open(packageAssets, path.c_str(), AASSET_MODE_BUFFER);
  if (!asset) return nullptr;
  const void* bytes = AAsset_getBuffer(asset);
  if (!bytes) {
    AAsset_close(asset);
    return nullptr;
  }
  return SkData::MakeWithProc(bytes, AAsset_getLength(asset),
      [](const void*, void* file) { AAsset_close(static_cast<AAsset*>(file)); }, asset);
}
}
