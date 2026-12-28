#pragma once
#include "font_policy.h"
#include <cstdint>
#include <functional>
#include <optional>
#include <unordered_set>

namespace peach_text {
inline constexpr char kIosLastResortFamily[] = "iOS LastResort";
inline constexpr char kColorEmojiFamily[] = "Noto Color Emoji";
inline constexpr char kColorEmojiFlagsFamily[] = "Noto Color Emoji Flags";
bool robotoAlias(const std::string& family, double& weight, double& width);

struct FontMetrics {
  double ascender, descender, lineGap, unitsPerEm;
  std::optional<double> capHeight, xHeight;
};
struct FontBounds { std::string axis; double min, max, def; };
struct RegisteredFontFace {
  std::string family, typographicFamily;
  bool italic;
  double weight, iosWeight;
  std::vector<FontBounds> axes;
};
struct NamedFontFace {
  std::string family, postScript;
  double weight;
  bool italic;
  FontMetrics metrics;
  std::string file;
};
class FontRegistry {
 public:
  FontTypography typography;
  explicit FontRegistry(std::function<int(const std::string&, const std::string&)> compareNames);
  void configure(std::vector<NamedFontFace> ios, std::vector<NamedFontFace> android, std::string androidSymbols);
  void reset();
  const std::vector<NamedFontFace>& namedFaces(bool android) const { return android ? androidFaces_ : iosFaces_; }
  struct Families {
    std::unordered_set<std::string> registered;
    std::unordered_map<std::string, std::string> folded;
    std::unordered_map<std::string, std::vector<RegisteredFontFace>> appFaces;
    std::unordered_map<std::string, FontMetrics> metrics;
    std::array<uint32_t, 3> localGenerations{};
    bool awaitingCascade = false;
    bool awaitingVariant = false;
  };
  Families* createWidgetFamilies();
  void dropWidgetFamilies(Families* families);
  void selectWidgetFamilies(Families* families);
  void registerFamily(const std::string& family, bool lazy, bool app = false, bool quiet = false);
  void registerAppFace(const std::vector<std::string>& aliases, RegisteredFontFace face);
  void unregisterAppFace(const std::string& alias, const std::string& name, bool keepFamily);
  void registerMetrics(const std::string& family, FontMetrics metrics);
  void noteSymbol();
  void setCssFamilies(std::vector<std::string> families);
  void markCompanion(const std::string& family, bool quiet = false);
  void markNamed(const std::string& postScript);
  void noteLanguage(const std::string& family);
  void setCascade(std::vector<std::string> families, bool lazy);
  const std::vector<std::string>& languages() const { return languages_; }
  void adoptLifetime(uint32_t registration, uint32_t collection, std::vector<std::string> languages);
  uint32_t generation(size_t index, const Families* families) const;
  // the active scope's registration, collection and resolution, then the shared miss counter
  std::array<uint32_t,4> generations{};
  bool registered(const std::string& family) const;
  const std::string* cssFace(const std::string& family) const;
  std::vector<std::string> families() const;
  std::string canonical(const std::string& family, bool android) const;
  std::string designFamily(const std::string& family, bool android) const;
  std::vector<std::string> designProviderFamilies(const std::string& family) const;
  std::string defaultFamily(bool android) const;
  bool defaultSystem(const std::string& family, bool android) const;
  bool system(const std::string& family, bool android) const;
  int namedFace(const std::string& family, std::optional<double> weight, std::optional<bool> italic, bool android) const;
  std::vector<std::string> resolve(const std::string& family, double weight, bool italic,
      std::optional<double> namedWeight, std::optional<bool> namedItalic,
      const std::vector<std::string>& variants, bool caseForms, bool android) const;
  std::vector<std::string> emojiFamilies() const;
  std::optional<FontMetrics> metrics(const std::string& family, std::optional<double> weight,
      std::optional<bool> italic, bool android) const;
  std::optional<std::vector<FontVariation>> variations(const std::string& family, double size,
      double weight, bool italic, std::optional<double> namedWeight, std::optional<bool> namedItalic,
      const std::optional<std::string>& explicitAxes, bool android);
  bool needsVariant(const std::vector<std::string>& variants, const std::string& family,
      bool caseForms, bool android) const;
  double letterSpacing(std::optional<double> spacing, double size, const std::string& family,
      double weight, std::optional<double> namedWeight, bool android) const;
  double tightening(double size, const std::string& family, bool android) const;
  inline static thread_local uint64_t nameFolds = 0;
  static std::string fold(const std::string& text);
 private:
  void advanceGeneration(size_t index, std::array<uint32_t, 3>& source);
  void publishGenerations();
  void ensureLookupCache() const;
  void clearLookupCache() const;
  std::unordered_map<std::string, std::string> cssFamilies_;
  std::array<uint32_t, 3> sharedGenerations_{};
  std::function<int(const std::string&, const std::string&)> compareNames_;
  const RegisteredFontFace* selectedAppFace(const std::string& family, double weight, bool italic,
      std::optional<double> namedWeight, std::optional<bool> namedItalic, bool android) const;
  std::string alias(const std::string& family) const;
  std::unordered_set<std::string> companions_, named_;
  Families baseFamilies_, systemFamilies_;
  Families* families_ = &baseFamilies_;
  std::unordered_set<Families*> widgetFamilies_;
  std::vector<NamedFontFace> iosFaces_, androidFaces_;
  struct PostScriptFace { size_t index; std::string family; };
  std::array<std::unordered_map<std::string, PostScriptFace>, 2> faceByPostScript_;
  std::array<std::unordered_map<std::string, std::vector<size_t>>, 2> facesByFamily_;
  std::vector<std::string> languages_, cascade_;
  std::string androidSymbols_;
  mutable const Families* cacheFamilies_ = nullptr;
  mutable uint32_t cacheResolutionGen_ = UINT32_MAX;
  mutable std::unordered_map<std::string, std::string> canonicalCache_;
  mutable std::unordered_map<std::string, bool> systemCache_[2];
};
std::vector<std::string> fontVariantFeatures(const std::vector<std::string>& variants);
struct FontNames {
  std::u16string family;
  std::optional<std::u16string> postScript, fullName;
};
class AppFontLoadState {
 public:
  explicit AppFontLoadState(const FontRegistry& registry) : registry_(registry) {}
  std::optional<std::vector<std::string>> aliases(const std::vector<std::string>& names, bool android) const;
  bool claim(const std::string& hash, const std::string& family);
  void remember(const std::string& family, std::vector<double> symbols);
  void forget(const std::string& family, const std::vector<double>& symbols, bool keepFamily);
  void retireAlias(const std::string& family);
  void accept(const std::string& hash);
  bool mapsSymbol(const std::string& family, double codePoint) const;
  bool registered(const std::string& family) const;
  std::vector<std::string> families() const;
  size_t hashCount() const { return hashes_.size(); }
  size_t seenCount() const { return seen_.size(); }
  bool hasWire = false;
  bool claimOrigin(const std::string& origin);
  uint32_t providerEpoch() const { return providerEpoch_; }
  int providerStatus(const std::u16string& url, bool active);
  double beginRegistration(std::u16string key);
  void finishRegistration(uint32_t id, bool success);
  void rememberNames(bool system, std::u16string key, std::optional<FontNames> names);
  bool knownSystemNames(const std::u16string& key, std::optional<FontNames> names);
  int namesStatus() const;
  std::vector<std::u16string> names(bool postScript) const;
  std::optional<std::u16string> namedData(const std::u16string& name) const;
  const auto& systemNames() const { return systemNames_; }
  void clearNames() { appNames_.clear(); systemNames_.clear(); }
  void reset();
 private:
  struct Registration { uint32_t id; bool complete; };
  uint32_t providerEpoch_ = 0;
  uint32_t nextRegistration_ = 0;
  std::unordered_map<std::u16string, Registration> registrations_;
  std::unordered_map<uint32_t, std::u16string> pendingRegistrations_;
  std::unordered_set<std::u16string> unavailableUrls_;
  const FontRegistry& registry_;
  std::unordered_set<std::string> hashes_, seen_, families_, origins_;
  std::unordered_map<std::string, std::vector<std::vector<double>>> symbols_;
  std::vector<std::pair<std::u16string, std::optional<FontNames>>> appNames_;
  std::unordered_map<std::u16string, std::optional<FontNames>> systemNames_;
};
std::optional<uint64_t> swapLazyFontScope(std::optional<uint64_t> node);
std::optional<uint64_t> lazyFontScope();
uint32_t lazyFontMissCount();
void demandNativeTextFonts(std::u16string_view text, bool android, int styles);
uintptr_t widgetFontScope();
uintptr_t selectWidgetFontScope(uintptr_t scope);
class ScopedWidgetFonts {
 public:
  explicit ScopedWidgetFonts(uintptr_t scope) : previous_(selectWidgetFontScope(scope)) {}
  ScopedWidgetFonts(const ScopedWidgetFonts&) = delete;
  ScopedWidgetFonts& operator=(const ScopedWidgetFonts&) = delete;
  ~ScopedWidgetFonts() { selectWidgetFontScope(previous_); }
 private:
  uintptr_t previous_;
};
uint32_t fontRegistrationGeneration();
uint32_t fontRegistrationGeneration(uintptr_t scope);
uint64_t fontPaintGeneration();
uint64_t fontPaintGeneration(uintptr_t scope);
uint64_t fontLayoutGeneration();
class LazyFontScope {
 public:
  explicit LazyFontScope(std::optional<uint64_t> node)
      : previous_(swapLazyFontScope(node)) {}
  LazyFontScope(const LazyFontScope&) = delete;
  LazyFontScope& operator=(const LazyFontScope&) = delete;
  ~LazyFontScope() { swapLazyFontScope(previous_); }
 private:
  std::optional<uint64_t> previous_;
};
inline bool fontFileSignature(const uint8_t* bytes, size_t length) {
  if (!bytes || length < 4) return false;
  const uint32_t signature = uint32_t(bytes[0]) << 24 | uint32_t(bytes[1]) << 16 | uint32_t(bytes[2]) << 8 | uint32_t(bytes[3]);
  switch (signature) {
    case 0x00010000: case 0x4f54544f: case 0x74727565: case 0x74797031: case 0x74746366: case 0x774f4646: case 0x774f4632: return true;
    default: return false;
  }
}
// the families a family resolves to at the regular weight and style, from the
// registry the font policy keeps (font_policy_wasm.cpp)
std::vector<std::string> resolveFontFamilies(const std::string& family, bool android);
#ifndef PEACH_GUEST
// asks the host for the word lists a line break in this heap just missed, once.
void fetchDemandedTextData();
#endif

}  // namespace peach_text
