#pragma once

#include <optional>
#include <string>
#include <vector>

#include "paragraph_program_writer.h"
#include "typography.h"

// the skparagraph styles a text's typography builds, shared by its paint
// paragraph and the paragraph yoga measures
namespace peach_text {

struct TextPlatform {
    bool android = false;
    // device pixels per point
    double scale = 1;
    bool dark = false;
    // ios shapes and places glyphs as coretext and textkit do
    bool appleText() const { return !android; }
};

TextPlatform textPlatform();
peach_paragraph_program::ParagraphStyle rasterStyle();

// text measures and draws at this scale rather than the device's while it lives
class DetachedTextScale {
public:
    explicit DetachedTextScale(double scale);
    ~DetachedTextScale();
    DetachedTextScale(const DetachedTextScale&) = delete;
    DetachedTextScale& operator=(const DetachedTextScale&) = delete;

private:
    double previous_;
};

// the size a font is set at: fitted by ratio, then the platform's rounding
double scaledFontSize(double fontSize, std::optional<double> ratio, const Typography& typography);

std::vector<std::string> fontVariants(uint32_t mask);

// the weight skparagraph matches a face by when no variation axis carries it
uint32_t paragraphFontWeight(double weight);

struct RunFont {
    std::vector<std::string> families;
    std::vector<peach_paragraph_program::Variation> variations;
    std::vector<peach_paragraph_program::Feature> features;
    peach_paragraph_program::FontFace face;
    // the weight an emoji or fallback run keeps when a variation axis carries the text's
    uint32_t fallbackWeight = 400;
    double letterSpacing = 0;
    bool androidLinearText = false;
};

// resolves the faces, axes, features and tracking of a run set at fontSize,
// asking the host for any companion face still unloaded
RunFont runFont(const Typography& typography, double fontSize, bool skipPairKerning = false);

bool strokesDecoration(const Typography& run);
bool drawsSwiftUIDecoration(const Typography& node, const Typography& run);
bool drawsTextKitUnderline(const Typography& node, const Typography& run);

// the skparagraph decoration bits a run keeps: none when native strokes it
uint32_t paragraphDecoration(const Typography& node, const Typography& run);

void applyShadow(peach_paragraph_program::TextStyle& style, const Typography& typography,
                 double rasterScale);

// a nested run's text style, merged over the paragraph root's. lineHeight is
// the shared paragraph line box, nullopt for a run that keeps natural metrics
peach_paragraph_program::TextStyle runTextStyle(const Typography& merged, const Typography& root,
                                                std::optional<double> fontScale,
                                                double rasterScale,
                                                std::optional<double> lineHeight,
                                                uint32_t* fallbackWeight);

}  // namespace peach_text
