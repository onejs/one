#pragma once

// the faces a Skia shaper can select and the selection UIKit makes for a
// React Native font request (RCTFontWithFontProperties): a family's static
// faces and each variable face's fvar named instances are candidates, a
// candidate's weight comes from its PostScript name suffix or else its
// weight trait (RCTGetFontWeight), and the closest UIFontWeight wins.
#include "include/core/SkFontArguments.h"
#include "include/core/SkRefCnt.h"
#include "include/core/SkString.h"
#include "include/core/SkTypeface.h"
#include "modules/skparagraph/include/TypefaceFontProvider.h"

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace peach_text {

struct FontAxisValue {
  uint32_t tag;
  double value;
};

struct FontSelection {
  // the registered alias naming exactly the selected face
  SkString alias;
  int weight = 400;
  bool italic = false;
  // the instance's coordinates, the automatic optical size, then explicit axes
  std::vector<SkFontArguments::VariationPosition::Coordinate> coordinates;
  // whether the face is SF Pro, whose tracking UIKit applies
  bool sfPro = false;
};

class FontCatalog {
 public:
  FontCatalog();
  // return the css @font-face alias or the family in the font's own name table
  std::string add(sk_sp<SkTypeface> typeface, std::string_view family = {});
  // the family the system font resolves to, empty before any face
  std::string_view systemFamily() const { const Face* face = systemFace(); return face ? std::string_view(face->family) : std::string_view(); }
  bool empty() const { return faces_.empty(); }
  sk_sp<skia::textlayout::TypefaceFontProvider> provider() const { return provider_; }
  void registerFaces(skia::textlayout::TypefaceFontProvider& fonts) const {
    for (const auto& face : faces_) fonts.registerTypeface(face.typeface, SkString(face.family.c_str()));
  }
  // family is the request's fontFamily ("" or "System" for the system font).
  // weight is 100 to 900; axes are explicit fontVariationSettings; features are
  // the run's OpenType feature tags.
  FontSelection select(std::string_view family, int weight, bool italic, double size,
      const FontAxisValue* axes, size_t axisCount, const uint32_t* features, size_t featureCount) const;

 private:
  struct Axis {
    uint32_t tag;
    float min, def, max;
  };
  struct Candidate {
    std::string name;  // PostScript name, as UIFont's fontName
    std::vector<float> coordinates;
    bool italic;
    double uiWeight;
  };
  struct Face {
    sk_sp<SkTypeface> typeface;
    SkString alias;
    std::string family;
    std::string postScript;
    std::string fullName;
    std::vector<Axis> axes;
    std::vector<Candidate> candidates;
    // whether the optical size follows the point size
    bool sizesItself = false;
  };
  const Face* systemFace() const;
  sk_sp<skia::textlayout::TypefaceFontProvider> provider_;
  std::vector<Face> faces_;
};

}  // namespace peach_text
