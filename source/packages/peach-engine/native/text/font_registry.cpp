#include "font_registry.h"
#include "../core/utf.h"
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <limits>
#include <set>
#include <unicode/unistr.h>
#include <unicode/locid.h>

namespace peach_text {
namespace {
constexpr const char* kSystem = "SF Pro";
constexpr const char* kVariant = "SF Pro Variant";
constexpr const char* kEmoji = "SootSimEmojiMetrics";
constexpr const char* kKeycap = ".SFCompact-LightG3";
const std::pair<const char*, const char*> kDesigns[] = {
  {"system-ui", kSystem}, {"ui-sans-serif", kSystem}, {"ui-serif", ".NewYork"},
  {"ui-rounded", "SF Pro Rounded"}, {"ui-monospace", "SF Mono"},
};
double requestedWeight(double weight, bool android) {
  if (!std::isfinite(weight)) return android ? 400 : 0;
  if (android) return weight;
  constexpr double weights[][2] = {{100,-0.8},{200,-0.6},{300,-0.4},{500,0.23},{600,0.3},{700,0.4},{800,0.56},{900,0.62}};
  for (const auto& entry : weights) if (weight == entry[0]) return entry[1];
  return 0;
}
void append(std::vector<std::string>& values, const std::string& value) {
  if (std::find(values.begin(), values.end(), value) == values.end()) values.push_back(value);
}
std::string firstFamily(const std::string& family) {
  std::string first = trimFontWhitespace(family.substr(0, family.find(',')));
  if (first.size() >= 2 && (first.front() == '\'' || first.front() == '"') &&
      first.back() == first.front()) {
    first = first.substr(1, first.size() - 2);
  }
  return first;
}
}

bool robotoAlias(const std::string& family, double& weight, double& width) {
  width = family.find("condensed") == std::string::npos ? 100 : 75;
  if (family == "sans-serif" || family == "sans-serif-condensed") weight = 400;
  else if (family == "sans-serif-thin") weight = 100;
  else if (family == "sans-serif-light" || family == "sans-serif-condensed-light") weight = 300;
  else if (family == "sans-serif-medium" || family == "sans-serif-condensed-medium") weight = 500;
  else if (family == "sans-serif-black") weight = 900;
  else return false;
  return true;
}

FontRegistry::FontRegistry(std::function<int(const std::string&, const std::string&)> compareNames)
    : compareNames_(std::move(compareNames)) {
  baseFamilies_.registered = {kSystem, kEmoji};
  baseFamilies_.folded = {{"sf pro", kSystem}, {"sootsimemojimetrics", kEmoji}};
  systemFamilies_ = baseFamilies_;
}
std::string FontRegistry::fold(const std::string& text) {
  ++nameFolds;
  std::string out;
  out.resize(text.size());
  bool ascii = true;
  for (size_t i = 0; i < text.size(); ++i) {
    const unsigned char c = static_cast<unsigned char>(text[i]);
    if (c >= 128) {
      ascii = false;
      break;
    }
    out[i] = (c >= 'A' && c <= 'Z') ? static_cast<char>(c + ('a' - 'A')) : static_cast<char>(c);
  }
  if (ascii) return out;
  auto name = icu::UnicodeString::fromUTF8(text);
  name.toLower(icu::Locale::getRoot());
  out.clear();
  name.toUTF8String(out);
  return out;
}
void FontRegistry::advanceGeneration(size_t index, std::array<uint32_t, 3>& source) {
  ++source[index];
  ++generations[index];
}
void FontRegistry::publishGenerations() {
  for (size_t i = 0; i < sharedGenerations_.size(); ++i)
    generations[i] = generation(i, families_);
}
uint32_t FontRegistry::generation(size_t index, const Families* families) const {
  return sharedGenerations_[index] + (families ? *families : baseFamilies_).localGenerations[index];
}
void FontRegistry::setCssFamilies(std::vector<std::string> families) {
  cssFamilies_.clear();
  for (auto& family : families) {
    auto key = fold(family);
    cssFamilies_.try_emplace(std::move(key), std::move(family));
  }
  advanceGeneration(1, sharedGenerations_);
}
void FontRegistry::configure(std::vector<NamedFontFace> ios, std::vector<NamedFontFace> android, std::string symbols) {
  iosFaces_ = std::move(ios); androidFaces_ = std::move(android); androidSymbols_ = std::move(symbols);
  for (bool isAndroid : {false, true}) {
    auto& byPs = faceByPostScript_[isAndroid];
    auto& byFamily = facesByFamily_[isAndroid];
    byPs.clear();
    byFamily.clear();
    const auto& faces = namedFaces(isAndroid);
    for (size_t i = 0; i < faces.size(); ++i) {
      std::string foldedFamily = fold(faces[i].family);
      byPs.try_emplace(fold(faces[i].postScript), PostScriptFace{i, foldedFamily});
      // a leading = asks for this file, whatever weight comes with it
      byPs.try_emplace("=" + fold(faces[i].postScript), PostScriptFace{i, foldedFamily});
      byFamily[std::move(foldedFamily)].push_back(i);
    }
  }
  advanceGeneration(2, sharedGenerations_);
}
void FontRegistry::clearLookupCache() const {
  cacheFamilies_ = nullptr;
  cacheResolutionGen_ = UINT32_MAX;
  canonicalCache_.clear();
  systemCache_[0].clear();
  systemCache_[1].clear();
}
void FontRegistry::ensureLookupCache() const {
  if (cacheFamilies_ != families_ || cacheResolutionGen_ != generations[2]) {
    canonicalCache_.clear();
    systemCache_[0].clear();
    systemCache_[1].clear();
    cacheFamilies_ = families_;
    cacheResolutionGen_ = generations[2];
  }
}
void FontRegistry::reset() {
  const auto localGenerations = baseFamilies_.localGenerations;
  baseFamilies_ = {};
  baseFamilies_.registered = {kSystem, kEmoji};
  baseFamilies_.folded = {{"sf pro", kSystem}, {"sootsimemojimetrics", kEmoji}};
  systemFamilies_ = baseFamilies_;
  baseFamilies_.localGenerations = localGenerations;
  companions_.clear(); named_.clear(); typography.reset();
  clearLookupCache();
  for (size_t i = 0; i < sharedGenerations_.size(); ++i)
    advanceGeneration(i, sharedGenerations_);
}
FontRegistry::Families* FontRegistry::createWidgetFamilies() {
  auto* families = new Families(systemFamilies_);
  widgetFamilies_.insert(families);
  return families;
}
void FontRegistry::dropWidgetFamilies(Families* families) {
  if (!families) return;
  if (families_ == families) {
    families_ = &baseFamilies_;
    publishGenerations();
  }
  if (cacheFamilies_ == families) clearLookupCache();
  widgetFamilies_.erase(families);
  delete families;
}
void FontRegistry::selectWidgetFamilies(Families* families) {
  families_ = families ? families : &baseFamilies_;
  publishGenerations();
}
void FontRegistry::registerFamily(const std::string& family, bool lazy, bool app, bool quiet) {
  if (family.empty() && !lazy) return;
  const auto folded = fold(family);
  const auto insert = [&](Families& faces) {
    faces.registered.insert(family);
    faces.folded.try_emplace(folded, family);
  };
  if (app) {
    insert(*families_);
  } else {
    const bool firstVariant = lazy && family == kVariant &&
                              !systemFamilies_.registered.contains(family);
    insert(baseFamilies_);
    insert(systemFamilies_);
    // the variant is opt-in. publish the face everywhere but only rebuild
    // collections that could have resolved it differently.
    const auto refresh = [](Families& faces) {
      ++faces.localGenerations[1];
      ++faces.localGenerations[2];
      faces.awaitingVariant = false;
    };
    for (auto* faces : widgetFamilies_) {
      if (firstVariant && (faces->awaitingVariant || faces->folded.contains(folded))) {
        refresh(*faces);
      }
      insert(*faces);
    }
    if (firstVariant) {
      refresh(baseFamilies_);
      publishGenerations();
      return;
    }
    if (quiet && lazy) {
      clearLookupCache();
      return;
    }
  }
  auto& source = app ? families_->localGenerations : sharedGenerations_;
  if (!lazy) advanceGeneration(0, source);
  advanceGeneration(1, source);
  advanceGeneration(2, source);
}
void FontRegistry::registerAppFace(const std::vector<std::string>& aliases, RegisteredFontFace face) {
  if (face.family.empty() || !std::isfinite(face.weight)) return;
  advanceGeneration(2, families_->localGenerations);
  const auto name = fold(face.family);
  constexpr std::pair<const char*, double> suffixes[] = {
    {"normal", 400}, {"ultralight", 100}, {"thin", 200}, {"light", 300}, {"regular", 400},
    {"medium", 500}, {"semibold", 600}, {"demibold", 600}, {"extrabold", 800}, {"ultrabold", 800},
    {"bold", 700}, {"heavy", 800}, {"black", 900},
  };
  bool named = false;
  for (const auto& [suffix, weight] : suffixes) if (name.ends_with(suffix)) {
    face.iosWeight = requestedWeight(weight, false); named = true; break;
  }
  if (!named) {
    constexpr double weights[][2] = {{100,-0.6},{200,-0.4},{300,-0.23},{400,0},{500,0.2},{600,0.3},{700,0.4},{800,0.6},{900,0.8},{1000,1}};
    const double weight = std::clamp(face.weight, 100.0, 1000.0);
    for (size_t i = 1; i < std::size(weights); ++i) if (weight <= weights[i][0]) {
      const auto& lo = weights[i - 1]; const auto& hi = weights[i];
      face.iosWeight = lo[1] + ((weight - lo[0]) / (hi[0] - lo[0])) * (hi[1] - lo[1]); break;
    }
  }
  for (const auto& alias : aliases) if (!alias.empty()) {
    auto& faces = families_->appFaces[alias];
    const auto found = std::find_if(faces.begin(), faces.end(), [&](const auto& other) { return other.family == face.family; });
    if (found == faces.end()) faces.push_back(face); else *found = face;
    if (compareNames_) {
      std::stable_sort(faces.begin(), faces.end(), [&](const auto& a, const auto& b) {
        return compareNames_(a.family, b.family) < 0;
      });
    }
  }
}
void FontRegistry::unregisterAppFace(const std::string& alias, const std::string& name, bool keepFamily) {
  if (auto found = families_->appFaces.find(alias); found != families_->appFaces.end()) {
    if (!keepFamily && name.empty()) {
      families_->appFaces.erase(found);
    } else {
      std::erase_if(found->second, [&](const auto& face) { return face.family == name; });
      if (found->second.empty()) {
        families_->appFaces.erase(found);
      } else if (keepFamily && !systemFamilies_.registered.contains(alias) && found->second.size() == 1) {
        if (const auto metric = families_->metrics.find(found->second.front().family);
            metric != families_->metrics.end()) {
          const FontMetrics refreshed = metric->second;
          families_->metrics.insert_or_assign(alias, refreshed);
        }
      }
    }
  }
  if (!keepFamily && !systemFamilies_.registered.contains(alias)) {
    families_->registered.erase(alias);
    const auto folded = fold(alias);
    if (auto found = families_->folded.find(folded); found != families_->folded.end() && found->second == alias) {
      const auto replacement = std::find_if(families_->registered.begin(), families_->registered.end(),
          [&](const auto& other) { return fold(other) == folded; });
      if (replacement == families_->registered.end()) families_->folded.erase(found);
      else found->second = *replacement;
    }
    families_->metrics.erase(alias);
  }
  for (size_t index = 0; index < families_->localGenerations.size(); ++index)
    advanceGeneration(index, families_->localGenerations);
}
void FontRegistry::registerMetrics(const std::string& family, FontMetrics metrics) {
  if (!family.empty() && std::isfinite(metrics.unitsPerEm) && metrics.unitsPerEm > 0 &&
      std::isfinite(metrics.ascender) && std::isfinite(metrics.descender) && std::isfinite(metrics.lineGap))
    families_->metrics.insert_or_assign(family, metrics);
  advanceGeneration(2, families_->localGenerations);
}
void FontRegistry::noteSymbol() { advanceGeneration(0, sharedGenerations_); }
void FontRegistry::markCompanion(const std::string& family, bool quiet) {
  companions_.insert(family);
  if (quiet) {
    clearLookupCache();
    return;
  }
  advanceGeneration(2, sharedGenerations_);
}
void FontRegistry::markNamed(const std::string& postScript) {
  named_.insert(postScript);
  advanceGeneration(2, sharedGenerations_);
}
void FontRegistry::noteLanguage(const std::string& family) {
  if (!family.empty() && family != kIosLastResortFamily) append(languages_, family);
  advanceGeneration(2, sharedGenerations_);
}
void FontRegistry::setCascade(std::vector<std::string> families, bool lazy) {
  const bool initial = lazy && cascade_.empty();
  cascade_ = std::move(families);
  if (!initial) {
    advanceGeneration(2, sharedGenerations_);
    return;
  }
  // the coverage table installs no faces. only waiting widgets and those
  // with an existing matching face can resolve text differently.
  ++baseFamilies_.localGenerations[2];
  for (auto* faces : widgetFamilies_) {
    if (faces->awaitingCascade || std::any_of(cascade_.begin(), cascade_.end(),
            [&](const auto& family) { return faces->registered.contains(family); }))
      ++faces->localGenerations[2];
    faces->awaitingCascade = false;
  }
  publishGenerations();
}
void FontRegistry::adoptLifetime(uint32_t registration, uint32_t collection, std::vector<std::string> languages) {
  sharedGenerations_[0] = registration - families_->localGenerations[0];
  sharedGenerations_[1] = collection - families_->localGenerations[1];
  ++sharedGenerations_[2];
  languages_ = std::move(languages);
  publishGenerations();
}
bool FontRegistry::registered(const std::string& family) const { return families_->registered.contains(family); }
const std::string* FontRegistry::cssFace(const std::string& family) const {
  if (cssFamilies_.empty()) return nullptr;
  const auto found = cssFamilies_.find(fold(family));
  return found == cssFamilies_.end() ? nullptr : &found->second;
}
std::vector<std::string> FontRegistry::families() const {
  std::vector<std::string> out(families_->registered.begin(), families_->registered.end());
  std::sort(out.begin(),out.end(),[](const auto& a, const auto& b) { return peach::utf16(a) < peach::utf16(b); });
  return out;
}
// the dot-prefixed names Peach's own system UI asks for by name
static bool internalSystemName(const std::string& family) {
  return family == kKeycap || family == ".NewYork";
}
static bool refusedName(const std::string& family) {
  return iosRefusesFontName(family) && !internalSystemName(family);
}
std::string FontRegistry::designFamily(const std::string& family, bool android) const {
  const auto first = firstFamily(family);
  if (!android && !first.empty() && !refusedName(first)) {
    const auto folded = fold(first);
    for (const auto& [key, value] : kDesigns) if (folded == key) return value;
  }
  return {};
}
std::vector<std::string> FontRegistry::designProviderFamilies(const std::string& family) const {
  std::vector<std::string> out;
  for (const auto& [key, value] : kDesigns) if (family == value && family != kSystem) out.emplace_back(key);
  return out;
}
std::string FontRegistry::canonical(const std::string& family, bool android) const {
  if (family.empty()) return {};
  if (android) return family;
  if (family == kSystem) return family;
  ensureLookupCache();
  if (const auto cached = canonicalCache_.find(family); cached != canonicalCache_.end())
    return cached->second;
  const auto first = firstFamily(family);
  const auto folded = fold(first);
  if (folded == "sf pro variant" && !registered(kVariant)) families_->awaitingVariant = true;
  std::string result = refusedName(first) ? kIosRefusedNameFace : "";
  if (result.empty()) for (const auto& [key, value] : kDesigns) if (folded == key) { result = value; break; }
  if (result.empty()) {
    if (registered(first)) result = first;
    else {
      const auto found = families_->folded.find(folded);
      result = found == families_->folded.end() ? family : found->second;
    }
  }
  if (canonicalCache_.size() < 256) canonicalCache_.emplace(family, result);
  return result;
}
std::string FontRegistry::defaultFamily(bool android) const { return android && registered("Roboto") ? "Roboto" : kSystem; }
bool FontRegistry::defaultSystem(const std::string& family, bool android) const {
  return family.empty() || family == "System" || family == defaultFamily(android) || family == "SF Pro Display" || family == "SF Pro Text";
}
int FontRegistry::namedFace(const std::string& family, std::optional<double> weight, std::optional<bool> italic, bool android) const {
  if (family.empty()) return -1;
  const auto& faces = namedFaces(android);
  const auto key = fold(family);
  const auto psFound = faceByPostScript_[android].find(key);
  if (key.starts_with('=')) return psFound == faceByPostScript_[android].end() ? -1 : static_cast<int>(psFound->second.index);
  const auto* named = psFound == faceByPostScript_[android].end() ? nullptr : &faces[psFound->second.index];
  static const std::string kMonospace = "monospace";
  const std::string& wanted = psFound != faceByPostScript_[android].end()
      ? psFound->second.family
      : (android && (key == "sans-serif-monospace" || key == "monaco")) ? kMonospace : key;
  const auto familyFound = facesByFamily_[android].find(wanted);
  if (familyFound == facesByFamily_[android].end()) return -1;
  const double matchWeight = weight ? requestedWeight(*weight, android) : named ? named->weight : requestedWeight(400, android);
  const bool matchItalic = italic.value_or(named && named->italic);
  int best = -1, fallback = -1;
  for (const size_t i : familyFound->second) {
    int& match = faces[i].italic == matchItalic ? best : fallback;
    if (match < 0 || std::abs(faces[i].weight - matchWeight) < std::abs(faces[match].weight - matchWeight)) match = static_cast<int>(i);
  }
  return best < 0 ? fallback : best;
}
const RegisteredFontFace* FontRegistry::selectedAppFace(const std::string& family, double weight, bool italic,
    std::optional<double> namedWeight, std::optional<bool> namedItalic, bool android) const {
  auto found = families_->appFaces.find(family);
  if (found == families_->appFaces.end()) return nullptr;
  if (!android && found->second.size() == 1 && (namedWeight || namedItalic)) {
    const auto& named = found->second.front();
    if (named.family == family && named.typographicFamily != family) {
      const auto related = families_->appFaces.find(named.typographicFamily);
      if (related != families_->appFaces.end()) {
        weight = namedWeight.value_or(named.weight);
        italic = namedItalic.value_or(named.italic);
        found = related;
      }
    }
  }
  if (found->second.size() < 2) return nullptr;
  const auto& faces = found->second;
  const bool slanted = std::any_of(faces.begin(), faces.end(), [&](const auto& face) { return face.italic == italic; });
  const double target = requestedWeight(weight, android);
  const RegisteredFontFace* best = nullptr;
  for (const auto& face : faces) {
    if (slanted && face.italic != italic) continue;
    const double distance = std::abs((android ? face.weight : face.iosWeight) - target);
    const double bestDistance = best ? std::abs((android ? best->weight : best->iosWeight) - target) : INFINITY;
    const double difference = distance - bestDistance;
    if (!best || difference < 0 || ((difference == 0 || std::isnan(difference)) && face.weight < best->weight)) best = &face;
  }
  return best;
}
std::string FontRegistry::alias(const std::string& family) const {
  for (const char* key : {"SF Pro Display", "SF Pro Text", "SF Pro Rounded", "SF Pro Graded", "SF Pro Width", "SF Compact", ".NewYork", "SF Mono"}) if (family == key) return kSystem;
  return family;
}
bool FontRegistry::system(const std::string& family, bool android) const {
  if (family.empty() || family == "System" || family == (android ? "Roboto" : kSystem)) return true;
  if (family.starts_with('=')) return false;
  ensureLookupCache();
  auto& cache = systemCache_[android ? 1 : 0];
  if (const auto cached = cache.find(family); cached != cache.end()) return cached->second;
  bool result = false;
  if (!designFamily(family, android).empty()) {
    result = true;
  } else {
    const auto key = canonical(family, android);
    if (key.empty() || key == "System" || key == (android ? "Roboto" : kSystem)) {
      result = true;
    } else if (android) {
      result = !registered(key);
    } else {
      bool isNamed = false;
      for (const auto& face : iosFaces_)
        if (face.family != kKeycap && (key == face.family || key == face.postScript)) { isNamed = true; break; }
      result = !isNamed && (companions_.contains(key) ? !families_->appFaces.contains(key) : !registered(key));
    }
  }
  if (cache.size() < 256) cache.emplace(family, result);
  return result;
}
std::vector<std::string> fontVariantFeatures(const std::vector<std::string>& variants) {
  std::vector<std::string> out;
  constexpr std::pair<const char*, const char*> features[] = {{"small-caps","smcp"},{"c2sc","c2sc"},{"oldstyle-nums","onum"},{"lining-nums","lnum"},{"tabular-nums","tnum"},{"proportional-nums","pnum"}};
  for (const auto& variant : variants) for (const auto& [key,value] : features) if (variant == key) append(out,value);
  return out;
}
bool FontRegistry::needsVariant(const std::vector<std::string>& variants, const std::string& family, bool caseForms, bool android) const {
  if (android || !system(family,android)) return false;
  if (caseForms) return true;
  for (const auto& tag : fontVariantFeatures(variants)) if (tag == "smcp" || tag == "c2sc" || tag == "tnum" || tag == "pnum") return true;
  return false;
}
std::vector<std::string> FontRegistry::resolve(const std::string& family, double weight, bool italic,
    std::optional<double> namedWeight, std::optional<bool> namedItalic,
    const std::vector<std::string>& variants, bool caseForms, bool android) const {
  const auto defaultName = defaultFamily(android);
  const auto raw = canonical(family.empty() ? defaultName : family, android);
  const auto design = designFamily(family,android);
  const auto& faces = android ? androidFaces_ : iosFaces_;
  const int named = registered(raw) && !named_.contains(raw) ? -1 : namedFace(raw,namedWeight,namedItalic,android);
  const auto requested = named >= 0 ? faces[named].postScript : registered(raw) ? raw : alias(raw);
  const auto* selected = design.empty() ? selectedAppFace(requested,weight,italic,namedWeight,namedItalic,android) : nullptr;
  std::string primary;
  if (const auto* css = cssFace(family)) {
    primary = *css;
  } else if (!design.empty()) {
    const auto key = fold(firstFamily(family));
    primary = registered(key) ? key : defaultName;
  } else {
    primary = selected && registered(selected->family) ? selected->family : registered(requested) ? requested : defaultName;
  }
  std::vector<std::string> out{primary};
  if (primary == defaultName && needsVariant(variants,family,caseForms,android)) {
    if (registered(kVariant)) out.insert(out.begin(), kVariant);
    else families_->awaitingVariant = true;
  }
  if (!android && primary == "SF Mono") {
    const int menlo = namedFace("Menlo", namedWeight.value_or(weight), namedItalic.value_or(italic), false);
    if (menlo >= 0 && registered(faces[menlo].postScript)) append(out, faces[menlo].postScript);
  }
  append(out,defaultName);
  if (!android && defaultName != kSystem) append(out,kSystem);
  for (const auto& name : languages_) if (registered(name)) append(out,name);
  if (!android) { for (const auto& name : cascade_) if (registered(name)) append(out,name); }
  else if (registered(androidSymbols_)) append(out,androidSymbols_);
  for (const char* name : {kColorEmojiFamily, kColorEmojiFlagsFamily})
    if (registered(name)) append(out, name);
  if (!android && registered(kIosLastResortFamily)) append(out, kIosLastResortFamily);
  return out;
}
std::vector<std::string> FontRegistry::emojiFamilies() const {
  std::vector<std::string> out;
  for (const char* name : {kColorEmojiFamily, kColorEmojiFlagsFamily})
    if (registered(name)) out.emplace_back(name);
  if (out.empty()) out.emplace_back(registered("Roboto") ? "Roboto" : kSystem);
  return out;
}
std::optional<FontMetrics> FontRegistry::metrics(const std::string& family, std::optional<double> weight, std::optional<bool> italic, bool android) const {
  if (family.empty()) return std::nullopt;
  const auto first = firstFamily(family);
  const auto resolved = resolve(first,weight.value_or(400),italic.value_or(false),weight,italic,{},false,android).front();
  const auto lookup = [&](const std::string& key) -> std::optional<FontMetrics> { const auto found = families_->metrics.find(key); return found == families_->metrics.end() ? std::nullopt : std::optional(found->second); };
  const auto named = [&] { return namedFace(canonical(first,android),weight,italic,android); };
  std::optional<FontMetrics> found;
  if (!resolved.empty() && resolved != first) found = lookup(resolved);
  else if (!(found = lookup(family)) && !(found = lookup(first))) found = lookup(alias(first));
  if (!found) if (const int face = named(); face >= 0) found = (android ? androidFaces_ : iosFaces_)[face].metrics;
  // ran ios 27: every kind of text gives helvetica 15% of its size more room, all above it
  if (found && !android && first.starts_with("Helvetica"))
    if (const int face = named(); face >= 0 && iosFaces_[face].family == "Helvetica") {
      found->ascender += 0.15 * found->unitsPerEm;
      found->lineGap = 0;
    }
  return found;
}
std::optional<std::vector<FontVariation>> FontRegistry::variations(const std::string& family, double size, double weight, bool italic,
    std::optional<double> namedWeight, std::optional<bool> namedItalic, const std::optional<std::string>& explicitAxes, bool android) {
  std::optional<std::vector<FontVariation>> out;
  if (android) {
    if (system(family,android)) {
      const int named = namedFace(family,namedWeight,namedItalic,android);
      if (named < 0 || !named_.contains(androidFaces_[named].postScript)) {
        double base, width;
        const bool alias = robotoAlias(family,base,width);
        const double safeWeight = std::isfinite(weight) ? weight : 400.0;
        out = {{"wght",alias ? std::min(1000.0,base + (safeWeight >= 700 ? 300 : 0)) : safeWeight},{"ital",italic ? 1.0 : 0.0}};
        if (alias && width == 75) out->push_back({"wdth",width});
      }
    }
  } else if (!system(family,android)) {
    const auto key = canonical(family,android); const auto found = families_->appFaces.find(key);
    if (found != families_->appFaces.end()) {
      const auto* selected = selectedAppFace(key,weight,italic,namedWeight,namedItalic,android);
      if (!selected && found->second.size() == 1) selected = &found->second.front();
      if (selected && !selected->axes.empty()) {
        out.emplace();
        for (const auto& axis : selected->axes) {
          const double requested = axis.axis == "wght" ? weight : axis.axis == "opsz" ? size : axis.def;
          const double lo = std::min(axis.min, axis.max), hi = std::max(axis.min, axis.max);
          out->push_back({axis.axis, std::isfinite(requested) && std::isfinite(lo) && std::isfinite(hi)
                                         ? std::clamp(requested, lo, hi)
                                         : axis.def});
        }
      }
    }
  } else out = typography.systemAxes(weight,size,canonical(family,android));
  if (!explicitAxes) return out;
  auto axes = typography.variations(out.value_or(std::vector<FontVariation>()),*explicitAxes,android);
  return !out && axes.empty() ? std::nullopt : std::optional(std::move(axes));
}
double FontRegistry::letterSpacing(std::optional<double> spacing, double size, const std::string& family, double weight, std::optional<double> namedWeight, bool android) const {
  const bool validSpacing = spacing.has_value() && std::isfinite(*spacing);
  if (android) return validSpacing ? *spacing : 0;
  const auto key = canonical(family,android);
  const int named = key == kKeycap ? namedFace(key,namedWeight,std::nullopt,false) : -1;
  const bool keycap = named >= 0 && named_.contains(iosFaces_[named].postScript);
  if (!system(family,android) && !keycap) return validSpacing ? *spacing : 0;
  const double tracking = typography.tracking(size,weight,key,keycap);
  return validSpacing ? tracking + *spacing : tracking;
}
double FontRegistry::tightening(double size, const std::string& family, bool android) const {
  if (android || !system(family,android)) return 0;
  const auto key = canonical(family,android);
  return key == "SF Pro Rounded" || key == "SF Compact" || key == ".NewYork" || key == "SF Mono" ? 0 : systemTighteningLimit(size);
}
std::optional<std::vector<std::string>> AppFontLoadState::aliases(const std::vector<std::string>& names, bool android) const {
  std::vector<std::string> out;
  for (const auto& name : names) if (!name.empty()) append(out,name);
  if (out.empty()) return std::nullopt;
  if (!android) std::erase_if(out, [&](const auto& name) { return !registry_.designFamily(name,false).empty(); });
  return out;
}
bool AppFontLoadState::claim(const std::string& hash, const std::string& family) {
  return seen_.insert(hash + "::" + family).second;
}
void AppFontLoadState::remember(const std::string& family, std::vector<double> symbols) {
  families_.insert(family);
  if (!symbols.empty()) symbols_[family].push_back(std::move(symbols));
}
void AppFontLoadState::forget(const std::string& family, const std::vector<double>& symbols, bool keepFamily) {
  if (!keepFamily) families_.erase(family);
  if (auto found = symbols_.find(family); found != symbols_.end()) {
    auto match = std::find(found->second.begin(), found->second.end(), symbols);
    if (match != found->second.end()) found->second.erase(match);
    if (found->second.empty()) symbols_.erase(found);
  }
}
void AppFontLoadState::retireAlias(const std::string& family) {
  families_.erase(family);
  symbols_.erase(family);
  const std::string suffix = "::" + family;
  std::erase_if(seen_, [&](const std::string& entry) { return entry.ends_with(suffix); });
}
void AppFontLoadState::accept(const std::string& hash) { hashes_.insert(hash); }
bool AppFontLoadState::mapsSymbol(const std::string& family, double codePoint) const {
  if (std::isnan(codePoint)) return false;
  const auto found = symbols_.find(family);
  if (found == symbols_.end()) return false;
  for (const auto& ranges : found->second) for (size_t at = 0; at + 1 < ranges.size(); at += 2) {
    if (codePoint < ranges[at]) break;
    if (codePoint <= ranges[at+1]) return true;
  }
  return false;
}
bool AppFontLoadState::registered(const std::string& family) const { return families_.contains(family); }
std::vector<std::string> AppFontLoadState::families() const {
  std::vector<std::string> out(families_.begin(),families_.end());
  std::sort(out.begin(),out.end(),[](const auto& a, const auto& b) { return peach::utf16(a) < peach::utf16(b); });
  return out;
}
bool AppFontLoadState::claimOrigin(const std::string& origin) { return origins_.insert(origin).second; }
void AppFontLoadState::rememberNames(bool system, std::u16string key, std::optional<FontNames> names) {
  if (system) { systemNames_.insert_or_assign(std::move(key), std::move(names)); return; }
  const auto found = std::find_if(appNames_.begin(), appNames_.end(), [&](const auto& entry) { return entry.first == key; });
  if (found == appNames_.end()) appNames_.emplace_back(std::move(key), std::move(names));
  else found->second = std::move(names);
}
bool AppFontLoadState::knownSystemNames(const std::u16string& key, std::optional<FontNames> names) {
  const auto found = systemNames_.find(key);
  if (found == systemNames_.end()) return false;
  if (names) found->second = std::move(names);
  return true;
}
int AppFontLoadState::namesStatus() const {
  for (const auto& [key, names] : appNames_) if (!names) return 1;
  for (const auto& [key, names] : systemNames_) if (!names) return 2;
  return 0;
}
std::vector<std::u16string> AppFontLoadState::names(bool postScript) const {
  std::set<std::u16string> result;
  const auto collect = [&](const auto& entries) {
    for (const auto& [key, names] : entries) if (names) {
      const auto value = postScript ? names->postScript : std::optional<std::u16string>(names->family);
      if (value && !value->empty()) result.insert(*value);
    }
  };
  collect(appNames_); collect(systemNames_);
  return {result.begin(), result.end()};
}
std::optional<std::u16string> AppFontLoadState::namedData(const std::u16string& name) const {
  for (const auto& [key, names] : appNames_) if (names && (names->postScript == name || names->fullName == name)) return key;
  return std::nullopt;
}
int AppFontLoadState::providerStatus(const std::u16string& url, bool active) {
  if (!active) return unavailableUrls_.insert(url).second ? 2 : 0;
  unavailableUrls_.erase(url);
  return 1;
}
double AppFontLoadState::beginRegistration(std::u16string key) {
  const auto [entry, inserted] = registrations_.try_emplace(std::move(key), Registration{0, false});
  if (!inserted) return entry->second.complete ? 0 : -double(entry->second.id);
  const auto id = ++nextRegistration_;
  entry->second.id = id;
  pendingRegistrations_.emplace(id, entry->first);
  return id;
}
void AppFontLoadState::finishRegistration(uint32_t id, bool success) {
  const auto pending = pendingRegistrations_.find(id);
  if (pending == pendingRegistrations_.end()) return;
  if (success) {
    if (auto entry = registrations_.find(pending->second); entry != registrations_.end())
      entry->second.complete = true;
  } else registrations_.erase(pending->second);
  pendingRegistrations_.erase(pending);
}
void AppFontLoadState::reset() {
  ++providerEpoch_;
  unavailableUrls_.clear();
  pendingRegistrations_.clear();
  registrations_.clear();
   hashes_.clear();seen_.clear();families_.clear();origins_.clear();symbols_.clear();appNames_.clear();systemNames_.clear();hasWire=false; }

}  // namespace peach_text
