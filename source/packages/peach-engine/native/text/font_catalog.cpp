#include "font_catalog.h"
#include "font_policy.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstring>

namespace peach_text {
namespace {

uint16_t u16(const uint8_t* p) { return static_cast<uint16_t>(p[0] << 8 | p[1]); }
uint32_t u32(const uint8_t* p) { return uint32_t(p[0]) << 24 | uint32_t(p[1]) << 16 | uint32_t(p[2]) << 8 | p[3]; }

std::vector<uint8_t> table(const SkTypeface& typeface, uint32_t tag) {
  std::vector<uint8_t> bytes(typeface.getTableSize(tag));
  if (!bytes.empty() && typeface.getTableData(tag, 0, bytes.size(), bytes.data()) != bytes.size()) bytes.clear();
  return bytes;
}

// an English name record: Windows UTF-16BE first, then Mac Roman
std::string nameOf(const std::vector<uint8_t>& name, uint16_t id) {
  if (name.size() < 6) return {};
  const uint16_t count = u16(&name[2]), storage = u16(&name[4]);
  std::string mac;
  for (uint16_t i = 0; i < count; ++i) {
    const size_t at = 6 + size_t(i) * 12;
    if (at + 12 > name.size()) break;
    const uint16_t platform = u16(&name[at]), language = u16(&name[at + 4]), nameId = u16(&name[at + 6]);
    const size_t length = u16(&name[at + 8]), offset = storage + size_t(u16(&name[at + 10]));
    if (nameId != id || offset + length > name.size()) continue;
    if (platform == 3 && language == 0x409) {
      std::string text;
      for (size_t k = 0; k + 1 < length; k += 2) {
        const uint16_t unit = u16(&name[offset + k]);
        if (unit < 0x80) text.push_back(static_cast<char>(unit));
      }
      return text;
    }
    if (platform == 1 && language == 0 && mac.empty())
      mac.assign(reinterpret_cast<const char*>(&name[offset]), length);
  }
  return mac;
}

std::string lower(std::string_view text) {
  std::string out(text);
  for (auto& c : out) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
  return out;
}

std::string withoutSpaces(std::string_view text) {
  std::string out;
  for (char c : text)
    if (c != ' ') out.push_back(c);
  return out;
}

// RCTGetFontWeight's suffixes in match order, as UIFontWeight values
constexpr struct {
  const char* suffix;
  double weight;
} kSuffixes[] = {{"normal", 0}, {"ultralight", -0.8}, {"extralight", -0.8}, {"thin", -0.6}, {"light", -0.4},
    {"regular", 0}, {"medium", 0.23}, {"semibold", 0.3}, {"demibold", 0.3}, {"extrabold", 0.56},
    {"ultrabold", 0.56}, {"bold", 0.4}, {"heavy", 0.56}, {"black", 0.62}};

// RCTUIFontWeightFromInteger's buckets for 100 to 900
constexpr double kRequested[] = {-0.8, -0.6, -0.4, 0, 0.23, 0.3, 0.4, 0.56, 0.62};

// CoreText's weight trait for an OS/2 weight class or wght coordinate
double coreTextWeight(double weight) {
  if (!std::isfinite(weight)) return 0;
  static constexpr double kStops[][2] = {{100, -0.6}, {200, -0.4}, {300, -0.23}, {400, 0}, {500, 0.2},
      {600, 0.3}, {700, 0.4}, {800, 0.6}, {900, 0.8}, {1000, 1}};
  if (weight <= kStops[0][0]) return kStops[0][1];
  for (size_t i = 1; i < std::size(kStops); ++i)
    if (weight <= kStops[i][0])
      return kStops[i - 1][1] + (kStops[i][1] - kStops[i - 1][1]) * (weight - kStops[i - 1][0]) /
          (kStops[i][0] - kStops[i - 1][0]);
  return 1;
}

double uiWeight(std::string_view name, double trait) {
  const auto folded = lower(name);
  for (const auto& entry : kSuffixes) {
    const size_t length = std::strlen(entry.suffix);
    if (folded.size() >= length && folded.compare(folded.size() - length, length, entry.suffix) == 0)
      return entry.weight;
  }
  return coreTextWeight(trait);
}

constexpr uint32_t kWght = SkSetFourByteTag('w', 'g', 'h', 't');
constexpr uint32_t kOpsz = SkSetFourByteTag('o', 'p', 's', 'z');
constexpr uint32_t kItal = SkSetFourByteTag('i', 't', 'a', 'l');
constexpr uint32_t kSlnt = SkSetFourByteTag('s', 'l', 'n', 't');
}  // namespace

FontCatalog::FontCatalog() : provider_(sk_make_sp<skia::textlayout::TypefaceFontProvider>()) {}

std::string FontCatalog::add(sk_sp<SkTypeface> typeface, std::string_view family) {
  if (!typeface) return {};
  Face face;
  const auto name = table(*typeface, SkSetFourByteTag('n', 'a', 'm', 'e'));
  face.family = family.empty() ? nameOf(name, 16) : std::string(family);
  if (face.family.empty()) face.family = nameOf(name, 1);
  if (face.family.empty()) {
    SkString family;
    typeface->getFamilyName(&family);
    face.family = family.c_str();
  }
  if (face.family.empty()) return {};
  face.postScript = nameOf(name, 6);
  face.fullName = nameOf(name, 4);
  const auto style = typeface->fontStyle();
  const auto fvar = table(*typeface, SkSetFourByteTag('f', 'v', 'a', 'r'));
  if (fvar.size() >= 16) {
    const uint16_t axesOffset = u16(&fvar[4]), axisCount = u16(&fvar[8]), axisSize = u16(&fvar[10]);
    const uint16_t instanceCount = u16(&fvar[12]), instanceSize = u16(&fvar[14]);
    const auto fixed = [&](size_t at) { return static_cast<float>(static_cast<int32_t>(u32(&fvar[at])) / 65536.0); };
    for (uint16_t i = 0; axisSize >= 20 && i < axisCount; ++i) {
      const size_t at = axesOffset + size_t(i) * axisSize;
      if (at + 20 > fvar.size()) break;
      face.axes.push_back({u32(&fvar[at]), fixed(at + 4), fixed(at + 8), fixed(at + 12)});
    }
    const size_t instances = axesOffset + size_t(axisCount) * axisSize;
    const size_t minInstanceSize = 4 + size_t(axisCount) * 4;
    const bool named = instanceSize >= minInstanceSize + 2;
    for (uint16_t i = 0; face.axes.size() == axisCount && instanceSize >= minInstanceSize && i < instanceCount; ++i) {
      const size_t at = instances + size_t(i) * instanceSize;
      if (at + instanceSize > fvar.size()) break;
      Candidate candidate;
      const auto subfamily = nameOf(name, u16(&fvar[at]));
      for (uint16_t a = 0; a < axisCount; ++a) candidate.coordinates.push_back(fixed(at + 4 + size_t(a) * 4));
      candidate.name = named ? nameOf(name, u16(&fvar[at + 4 + size_t(axisCount) * 4])) : std::string();
      if (candidate.name.empty()) candidate.name = withoutSpaces(face.family) + "-" + withoutSpaces(subfamily);
      double weight = style.weight();
      candidate.italic = lower(subfamily).find("italic") != std::string::npos;
      for (uint16_t a = 0; a < axisCount; ++a) {
        if (face.axes[a].tag == kWght) weight = candidate.coordinates[a];
        if (face.axes[a].tag == kItal) candidate.italic = candidate.italic || candidate.coordinates[a] >= 1;
        if (face.axes[a].tag == kSlnt) candidate.italic = candidate.italic || candidate.coordinates[a] != 0;
      }
      candidate.uiWeight = uiWeight(candidate.name, weight);
      face.candidates.push_back(std::move(candidate));
    }
  }
  // as font_data.cpp reads it: a STAT table, and every named instance at the axis default
  face.sizesItself = !table(*typeface, SkSetFourByteTag('S', 'T', 'A', 'T')).empty();
  for (size_t a = 0; a < face.axes.size(); ++a)
    if (face.axes[a].tag == kOpsz)
      for (const auto& candidate : face.candidates)
        if (candidate.coordinates[a] != face.axes[a].def) face.sizesItself = false;
  if (face.candidates.empty()) {
    const auto postScript = face.postScript.empty() ? face.family : face.postScript;
    face.candidates.push_back({postScript, {}, style.slant() != SkFontStyle::kUpright_Slant,
        uiWeight(postScript, style.weight())});
  }
  face.alias = SkStringPrintf("peach-face-%zu", faces_.size());
  provider_->registerTypeface(typeface, face.alias);
  // a css family list matches faces by family name, weight and slant
  provider_->registerTypeface(typeface, SkString(face.family.c_str()));
  face.typeface = std::move(typeface);
  faces_.push_back(std::move(face));
  return faces_.back().family;
}

const FontCatalog::Face* FontCatalog::systemFace() const {
  for (const auto& face : faces_)
    if (face.family == "SF Pro" && !face.candidates.empty() && !face.candidates.front().italic)
      return &face;
  return faces_.empty() ? nullptr : &faces_.front();
}

FontSelection FontCatalog::select(std::string_view family, int weight, bool italic, double size,
    const FontAxisValue* axes, size_t axisCount, const uint32_t* features, size_t featureCount) const {
  FontSelection selection;
  const Face* system = systemFace();
  if (!system) return selection;
  // a css family list selects by its first family, as FontRegistry resolves it
  std::string first = trimFontWhitespace(std::string(family.substr(0, family.find(','))));
  if (first.size() >= 2 && (first.front() == '\'' || first.front() == '"') && first.back() == first.front())
    first = first.substr(1, first.size() - 2);
  family = first;
  // RCTGetFontDescriptorSystemDesign's families are designs of the system font
  std::string_view wanted = family;
  const auto folded = lower(family);
  if (folded == "ui-serif") wanted = "New York";
  else if (folded == "ui-rounded") wanted = "SF Pro Rounded";
  else if (folded == "ui-monospace") wanted = "SF Mono";
  else if (folded == "monospace" || folded == "serif" || folded == "sans-serif") wanted = folded;
  if (family.empty() || family == "System" || folded == "system-ui") wanted = system->family;
  // the system face ships smcp, c2sc, tnum and pnum in its companion, same outlines and cmap
  // (scripts/build/sf-pro-font.py --extras)
  if (wanted == "SF Pro" && features)
    for (size_t f = 0; f < featureCount; ++f)
      if (features[f] == SkSetFourByteTag('s', 'm', 'c', 'p') || features[f] == SkSetFourByteTag('c', '2', 's', 'c') ||
          features[f] == SkSetFourByteTag('t', 'n', 'u', 'm') ||
          features[f] == SkSetFourByteTag('p', 'n', 'u', 'm')) {
        for (const auto& face : faces_)
          if (face.family == "SF Pro Variant") wanted = face.family;
        break;
      }
  auto members = [&](std::string_view name) {
    std::vector<const Face*> found;
    for (const auto& face : faces_)
      if (face.family == name) found.push_back(&face);
    return found;
  };
  auto faces = members(wanted);
  if (faces.empty() && folded == "ui-monospace") faces = members("monospace");
  if (faces.empty() && folded == "ui-serif") faces = members("serif");
  const Face* chosen = nullptr;
  const Candidate* best = nullptr;
  Candidate namedDefault;
  // a font name rather than a family selects that font's family
  if (faces.empty()) {
    for (const auto& face : faces_) {
      const bool baseName = face.postScript == wanted || face.fullName == wanted;
      const auto found = std::ranges::find(
          face.candidates, baseName ? std::string_view(face.postScript) : wanted, &Candidate::name);
      if (found != face.candidates.end()) {
        chosen = &face;
        best = &*found;
        break;
      }
      if (baseName) {
        const auto style = face.typeface->fontStyle();
        const auto& name = face.postScript.empty() ? face.fullName : face.postScript;
        namedDefault = {name, {}, style.slant() != SkFontStyle::kUpright_Slant, uiWeight(name, style.weight())};
        chosen = &face;
        best = &namedDefault;
        break;
      }
    }
    if (chosen) faces = members(chosen->family);
  }
  if (faces.empty()) faces = members(system->family);
  if (faces.empty()) return selection;
  const int clampedWeight = std::clamp(weight, 100, 900);
  double requested = kRequested[std::clamp((clampedWeight + 50) / 100 - 1, 0, 8)];
  if (best && requested == 0) requested = best->uiWeight;
  double closest = INFINITY;
  for (const Face* face : faces)
    for (const auto& candidate : face->candidates) {
      if (candidate.italic != italic) continue;
      if (std::abs(candidate.uiWeight - requested) < std::abs(closest - requested)) {
        chosen = face;
        best = &candidate;
        closest = candidate.uiWeight;
      }
    }
  if (!best) {
    chosen = faces.front();
    if (chosen->candidates.empty()) return selection;
    best = &chosen->candidates.front();
  }
  selection.alias = chosen->alias;
  selection.sfPro = chosen->family == "SF Pro" || chosen->family == "SF Pro Variant";
  selection.italic = best->italic;
  selection.weight = weight;
  for (size_t a = 0; a < best->coordinates.size() && a < chosen->axes.size(); ++a)
    selection.coordinates.push_back({chosen->axes[a].tag, best->coordinates[a]});
  auto set = [&](uint32_t tag, float value) {
    for (auto& coordinate : selection.coordinates)
      if (coordinate.axis == tag) {
        coordinate.value = value;
        return;
      }
    selection.coordinates.push_back({tag, value});
  };
  // CoreText's automatic optical size follows the point size within the axis
  if (std::isfinite(size) && (chosen->sizesItself || selection.sfPro)) {
    for (const auto& axis : chosen->axes) {
      if (axis.tag == kOpsz) {
        const float lo = std::min(axis.min, axis.max), hi = std::max(axis.min, axis.max);
        set(kOpsz, std::clamp(static_cast<float>(size), lo, hi));
      }
    }
  }
  if (axes) {
    for (size_t i = 0; i < axisCount; ++i)
      if (std::isfinite(axes[i].value)) set(axes[i].tag, static_cast<float>(axes[i].value));
  }
  return selection;
}

}  // namespace peach_text
