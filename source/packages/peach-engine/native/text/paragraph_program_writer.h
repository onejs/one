#pragma once

#include <array>
#include <cstdint>
#include <cstring>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

// writes the paragraph program native/text/paragraph.cpp reads: a sixteen byte
// header, the paragraph style, then one operation per builder call. words are
// little endian and strings carry byte lengths padded to four
namespace peach_paragraph_program {

struct Color {
    float r = 0, g = 0, b = 0, a = 1;
};

struct FontFace {
    uint32_t weight = 400, width = 5, slant = 0;
};

struct Shadow {
    Color color;
    float x = 0, y = 0, blur = 0;
};

struct Feature {
    std::string name;
    uint32_t value = 0;
};

struct Variation {
    std::string axis;
    float value = 0;
};

struct TextStyle {
    Color color;
    std::optional<Color> foreground, background, decorationColor;
    uint32_t decoration = 0;
    float decorationThickness = 0;
    uint32_t decorationStyle = 0, baseline = 0;
    float fontSize = -1, letterSpacing = 0, wordSpacing = 0, heightMultiplier = -1;
    bool halfLeading = false;
    bool androidLinearText = false;
    FontFace font;
    std::string locale;
    std::vector<std::string> families;
    std::vector<Shadow> shadows;
    std::vector<Feature> features;
    std::vector<Variation> variations;
    float baselineShift = 0;
};

struct Strut {
    std::vector<std::string> families;
    FontFace font;
    float fontSize = -1, heightMultiplier = -1, leading = 0;
    bool halfLeading = false, enabled = false, forceHeight = false;
};

struct ParagraphStyle {
    bool disableHinting = false, disableSubpixel = false, coreTextGlyphs = false,
         coreTextHorizontalPhases = false, deferOverlongWords = false,
         replaceTabCharacters = false, applyRoundingHack = true, attachmentsMayGrow = false,
         platformTabStops = true, renderSoftHyphens = false;
    float localBaselineScale = 0, advanceRoundingScale = 0, textKitBaselineOffset = 0;
    std::vector<float> textKitLineHeights, paragraphGaps;
    std::vector<uint32_t> paragraphDirections;
    std::string ellipsis;
    float heightMultiplier = -1;
    uint32_t maxLines = 0, textAlign = 4, textDirection = 1, textHeightBehavior = 0;
    TextStyle textStyle;
    Strut strut;
};

class Writer {
public:
    // a rich paragraph keeps its source utf16 so paragraph ranges index it
    explicit Writer(const ParagraphStyle& style, bool preserveSource = false)
        : bytes_(16), preserveSource_(preserveSource) {
        word((style.disableHinting ? 1 : 0) | (style.disableSubpixel ? 2 : 0) |
             (style.coreTextGlyphs ? 4 : 0) | (style.coreTextHorizontalPhases ? 8 : 0) |
             (style.deferOverlongWords ? 16 : 0) | (style.replaceTabCharacters ? 32 : 0) |
             (style.applyRoundingHack ? 64 : 0) | (style.attachmentsMayGrow ? 128 : 0) |
             (style.platformTabStops ? 256 : 0) | (style.renderSoftHyphens ? 512 : 0));
        scalar(style.localBaselineScale);
        scalar(style.advanceRoundingScale);
        scalar(style.textKitBaselineOffset);
        word(static_cast<uint32_t>(style.textKitLineHeights.size()));
        for (float height : style.textKitLineHeights) scalar(height);
        word(static_cast<uint32_t>(style.paragraphGaps.size()));
        for (float gap : style.paragraphGaps) scalar(gap);
        word(static_cast<uint32_t>(style.paragraphDirections.size()));
        for (uint32_t direction : style.paragraphDirections) word(direction);
        string(style.ellipsis);
        scalar(style.heightMultiplier);
        word(style.maxLines);
        word(style.textAlign);
        word(style.textDirection);
        word(style.textHeightBehavior);
        textStyle(style.textStyle);
        strings(style.strut.enabled ? style.strut.families : std::vector<std::string>());
        font(style.strut.font);
        scalar(style.strut.fontSize);
        scalar(style.strut.heightMultiplier);
        word(style.strut.halfLeading);
        scalar(style.strut.leading);
        word(style.strut.enabled);
        word(style.strut.forceHeight);
        operationsOffset_ = bytes_.size();
    }

    void pushStyle(const TextStyle& style) {
        operation(1);
        textStyle(style);
    }

    void addText(std::string_view utf8) {
        operation(2);
        string(utf8);
    }

    bool preservesSource() const { return preserveSource_; }

    void addSource(std::u16string_view utf16) {
        operation(6);
        word(static_cast<uint32_t>(utf16.size()));
        const size_t at = bytes_.size();
        bytes_.resize(at + utf16.size() * 2);
        std::memcpy(bytes_.data() + at, utf16.data(), utf16.size() * 2);
        bytes_.resize((bytes_.size() + 3) & ~size_t{3});
    }

    // the attributes of the paragraphs the following text starts; restore
    // returns to an enclosing run's without claiming an empty paragraph
    // values: first line, head and tail indent, minimum, maximum and multiple line height, line
    // spacing, spacing after and before
    void paragraphAttributes(uint32_t index, const std::array<double, 9>& values, int32_t textAlign,
                             bool restore) {
        operation(5);
        word(index);
        for (double value : values) {
            bytes_.resize(bytes_.size() + 8);
            std::memcpy(bytes_.data() + bytes_.size() - 8, &value, 8);
        }
        word(static_cast<uint32_t>(textAlign));
        word(restore ? 1 : 0);
    }

    void pop() { operation(3); }

    void reset() {
        bytes_.resize(operationsOffset_);
        operations_ = 0;
    }

    void addPlaceholder(float width, float height, uint32_t alignment, uint32_t baseline,
                        float offset) {
        operation(4);
        scalar(width);
        scalar(height);
        word(alignment);
        word(baseline);
        scalar(offset);
    }

    // the finished program; the writer keeps taking operations after it
    std::vector<uint8_t>& finish() {
        put(0, 0x50504731);
        put(4, static_cast<uint32_t>(bytes_.size()));
        put(8, operations_);
        put(12, 0);
        return bytes_;
    }

private:
    void put(size_t at, uint32_t value) { std::memcpy(bytes_.data() + at, &value, 4); }

    void word(uint32_t value) {
        bytes_.resize(bytes_.size() + 4);
        put(bytes_.size() - 4, value);
    }

    void scalar(float value) {
        bytes_.resize(bytes_.size() + 4);
        std::memcpy(bytes_.data() + bytes_.size() - 4, &value, 4);
    }

    void string(std::string_view value) {
        word(static_cast<uint32_t>(value.size()));
        bytes_.insert(bytes_.end(), value.begin(), value.end());
        bytes_.resize((bytes_.size() + 3) & ~size_t{3});
    }

    void strings(const std::vector<std::string>& values) {
        word(static_cast<uint32_t>(values.size()));
        for (const auto& value : values) string(value);
    }

    void color(const Color& value) {
        scalar(value.r);
        scalar(value.g);
        scalar(value.b);
        scalar(value.a);
    }

    void optionalColor(const std::optional<Color>& value) {
        word(value ? 1 : 0);
        if (value) color(*value);
    }

    void font(const FontFace& face) {
        word(face.weight);
        word(face.width);
        word(face.slant);
    }

    void textStyle(const TextStyle& style) {
        color(style.color);
        optionalColor(style.foreground);
        optionalColor(style.background);
        word(style.decoration);
        scalar(style.decorationThickness);
        optionalColor(style.decorationColor);
        word(style.decorationStyle);
        word(style.baseline);
        scalar(style.fontSize);
        scalar(style.letterSpacing);
        scalar(style.wordSpacing);
        scalar(style.heightMultiplier);
        word((style.halfLeading ? 1 : 0) | (style.androidLinearText ? 2 : 0));
        font(style.font);
        string(style.locale);
        strings(style.families);
        word(static_cast<uint32_t>(style.shadows.size()));
        for (const auto& shadow : style.shadows) {
            color(shadow.color);
            scalar(shadow.x);
            scalar(shadow.y);
            scalar(shadow.blur);
        }
        word(static_cast<uint32_t>(style.features.size()));
        for (const auto& feature : style.features) {
            string(feature.name);
            word(feature.value);
        }
        word(static_cast<uint32_t>(style.variations.size()));
        for (const auto& variation : style.variations) {
            string(variation.axis);
            scalar(variation.value);
        }
        scalar(style.baselineShift);
    }

    void operation(uint32_t kind) {
        word(kind);
        operations_++;
    }

    std::vector<uint8_t> bytes_;
    size_t operationsOffset_ = 0;
    bool preserveSource_ = false;
    uint32_t operations_ = 0;
};

}  // namespace peach_paragraph_program
