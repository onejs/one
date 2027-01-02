// Copyright 2019 Google LLC
#ifndef ParagraphStyle_DEFINED
#define ParagraphStyle_DEFINED

#include "include/core/SkFontStyle.h"
#include "include/core/SkScalar.h"
#include "include/core/SkString.h"
#include "modules/skparagraph/include/DartTypes.h"
#include "modules/skparagraph/include/TextStyle.h"

#include <stddef.h>
#include <algorithm>
#include <limits>
#include <string>
#include <utility>
#include <vector>

namespace skia {
namespace textlayout {

struct StrutStyle {
    StrutStyle();

    const std::vector<SkString>& getFontFamilies() const { return fFontFamilies; }
    void setFontFamilies(std::vector<SkString> families) { fFontFamilies = std::move(families); }

    SkFontStyle getFontStyle() const { return fFontStyle; }
    void setFontStyle(SkFontStyle fontStyle) { fFontStyle = fontStyle; }

    SkScalar getFontSize() const { return fFontSize; }
    void setFontSize(SkScalar size) { fFontSize = size; }

    void setHeight(SkScalar height) { fHeight = height; }
    SkScalar getHeight() const { return fHeight; }

    void setLeading(SkScalar Leading) { fLeading = Leading; }
    SkScalar getLeading() const { return fLeading; }

    bool getStrutEnabled() const { return fEnabled; }
    void setStrutEnabled(bool v) { fEnabled = v; }

    bool getForceStrutHeight() const { return fForceHeight; }
    void setForceStrutHeight(bool v) { fForceHeight = v; }

    bool getHeightOverride() const { return fHeightOverride; }
    void setHeightOverride(bool v) { fHeightOverride = v; }

    void setHalfLeading(bool halfLeading) { fHalfLeading = halfLeading; }
    bool getHalfLeading() const { return fHalfLeading; }

    bool operator==(const StrutStyle& rhs) const {
        return this->fEnabled == rhs.fEnabled &&
               this->fHeightOverride == rhs.fHeightOverride &&
               this->fForceHeight == rhs.fForceHeight &&
               this->fHalfLeading == rhs.fHalfLeading &&
               nearlyEqual(this->fLeading, rhs.fLeading) &&
               nearlyEqual(this->fHeight, rhs.fHeight) &&
               nearlyEqual(this->fFontSize, rhs.fFontSize) &&
               this->fFontStyle == rhs.fFontStyle &&
               this->fFontFamilies == rhs.fFontFamilies;
    }

private:

    std::vector<SkString> fFontFamilies;
    SkFontStyle fFontStyle;
    SkScalar fFontSize;
    SkScalar fHeight;
    SkScalar fLeading;
    bool fForceHeight;
    bool fEnabled;
    bool fHeightOverride;
    // true: half leading.
    // false: scale ascent/descent with fHeight.
    bool fHalfLeading;
};

struct ParagraphStyle {
    ParagraphStyle();

    bool operator==(const ParagraphStyle& rhs) const {
        return this->fHeight == rhs.fHeight && this->fEllipsis == rhs.fEllipsis &&
               this->fEllipsisUtf16 == rhs.fEllipsisUtf16 &&
               this->fTextDirection == rhs.fTextDirection && this->fTextAlign == rhs.fTextAlign &&
               this->fDefaultTextStyle == rhs.fDefaultTextStyle &&
               this->fReplaceTabCharacters == rhs.fReplaceTabCharacters &&
               this->fTabInterval == rhs.fTabInterval && this->fTabStopCount == rhs.fTabStopCount &&
               this->fFakeMissingFontStyles == rhs.fFakeMissingFontStyles &&
               this->fRenderSoftHyphens == rhs.fRenderSoftHyphens &&
               this->fWordSpacingByCSSSpec == rhs.fWordSpacingByCSSSpec;
    }

    const StrutStyle& getStrutStyle() const { return fStrutStyle; }
    void setStrutStyle(StrutStyle strutStyle) { fStrutStyle = std::move(strutStyle); }

    const TextStyle& getTextStyle() const { return fDefaultTextStyle; }
    void setTextStyle(const TextStyle& textStyle) { fDefaultTextStyle = textStyle; }

    TextDirection getTextDirection() const { return fTextDirection; }
    void setTextDirection(TextDirection direction) { fTextDirection = direction; }

    TextAlign getTextAlign() const { return fTextAlign; }
    void setTextAlign(TextAlign align) { fTextAlign = align; }

    size_t getMaxLines() const { return fLinesLimit; }
    void setMaxLines(size_t maxLines) { fLinesLimit = maxLines; }

    SkString getEllipsis() const { return fEllipsis; }
    std::u16string getEllipsisUtf16() const { return fEllipsisUtf16; }
    void setEllipsis(const std::u16string& ellipsis) {  fEllipsisUtf16 = ellipsis; }
    void setEllipsis(const SkString& ellipsis) { fEllipsis = ellipsis; }

    SkScalar getHeight() const { return fHeight; }
    void setHeight(SkScalar height) { fHeight = height; }

    TextHeightBehavior getTextHeightBehavior() const { return fTextHeightBehavior; }
    void setTextHeightBehavior(TextHeightBehavior v) { fTextHeightBehavior = v; }

    bool unlimited_lines() const {
        return fLinesLimit == std::numeric_limits<size_t>::max();
    }
    bool ellipsized() const { return !fEllipsis.isEmpty() || !fEllipsisUtf16.empty(); }
    TextAlign effective_align() const { return this->effective_align(fTextDirection); }
    TextAlign effective_align(TextDirection direction) const;
    bool hintingIsOn() const { return fHintingIsOn; }
    void turnHintingOff() { fHintingIsOn = false; }
    // off: painted glyph origins land on whole device pixels, as CoreText draws
    // them; shaping keeps subpixel advances
    bool subpixelIsOn() const { return fSubpixelIsOn; }
    void turnSubpixelOff() { fSubpixelIsOn = false; }
    bool coreTextGlyphs() const { return fCoreTextGlyphs; }
    bool coreTextHorizontalPhases() const { return fCoreTextHorizontalPhases; }
    void setCoreTextHorizontalPhases(bool value) { fCoreTextHorizontalPhases = value; }
    void setCoreTextGlyphs(bool value) { fCoreTextGlyphs = value; }
    SkScalar localBaselineScale() const { return fLocalBaselineScale; }
    void setLocalBaselineScale(SkScalar scale) { fLocalBaselineScale = scale; }
    // positive: android device scale for advances; with non-subpixel paint,
    // shape at minikin's truncated device size and retain the original paint size
    SkScalar advanceRoundingScale() const { return fAdvanceRoundingScale; }
    void setAdvanceRoundingScale(SkScalar scale) { fAdvanceRoundingScale = scale; }
    // on: a word wider than the line moves to a line of its own before it is
    // broken by character, as textkit's word wrapping does; off: skia fills the
    // current line with the word's leading characters
    bool deferOverlongWords() const { return fDeferOverlongWords; }
    void setDeferOverlongWords(bool value) { fDeferOverlongWords = value; }
    bool attachmentsMayGrow() const { return fAttachmentsMayGrow; }
    void setAttachmentsMayGrow(bool value) { fAttachmentsMayGrow = value; }

    // on: a word wider than the line overflows a line of its own unbroken, as
    // css overflow-wrap: normal lays it out
    bool keepOverlongWords() const { return fKeepOverlongWords; }
    void setKeepOverlongWords(bool value) { fKeepOverlongWords = value; }
    // non-empty: line metrics follow textkit with react native's baseline
    // offset; entry i is the line height of hard paragraph i's first character
    // (0 for natural height), applied to every line of that paragraph
    const std::vector<SkScalar>& textKitLineHeights() const { return fTextKitLineHeights; }
    void setTextKitLineHeights(std::vector<SkScalar> heights) {
        fTextKitLineHeights = std::move(heights);
    }
    SkScalar textKitBaselineOffset() const { return fTextKitBaselineOffset; }
    void setTextKitBaselineOffset(SkScalar offset) { fTextKitBaselineOffset = offset; }
    // entry i is the space textkit leaves between hard paragraphs i and i + 1
    const std::vector<SkScalar>& paragraphGaps() const { return fParagraphGaps; }
    void setParagraphGaps(std::vector<SkScalar> gaps) { fParagraphGaps = std::move(gaps); }
    // one direction per paragraph of the text, or none where they all read the style's way
    const std::vector<TextDirection>& paragraphDirections() const { return fParagraphDirections; }
    void setParagraphDirections(std::vector<TextDirection> directions) { fParagraphDirections = std::move(directions); }

    bool fakeMissingFontStyles() const { return fFakeMissingFontStyles; }
    void setFakeMissingFontStyles(bool value) { fFakeMissingFontStyles = value; }

    bool getReplaceTabCharacters() const { return fReplaceTabCharacters; }
    void setReplaceTabCharacters(bool value) { fReplaceTabCharacters = value; }

    // a tab reaches the next multiple of the interval, measured from the start of the hard
    // line, and past the last stop starts a new line, or has no width in a one-line text.
    // a zero interval leaves tabs to the font; a zero count never runs out of stops
    SkScalar tabInterval() const { return fTabInterval; }
    size_t tabStopCount() const { return fTabStopCount; }
    void setTabStops(SkScalar interval, size_t count) { fTabInterval = interval; fTabStopCount = count; }

    bool getApplyRoundingHack() const { return fApplyRoundingHack; }
    void setApplyRoundingHack(bool value) { fApplyRoundingHack = value; }

    bool getLetterSpacingByCSSSpec() const { return fLetterSpacingByCSSSpec; }
    void setLetterSpacingByCSSSpec(bool value) { fLetterSpacingByCSSSpec = value; }

    bool getWordSpacingByCSSSpec() const { return fWordSpacingByCSSSpec; }
    void setWordSpacingByCSSSpec(bool value) { fWordSpacingByCSSSpec = value; }

    bool getRenderSoftHyphens() const { return fRenderSoftHyphens; }
    void setRenderSoftHyphens(bool value) { fRenderSoftHyphens = value; }

private:
    StrutStyle fStrutStyle;
    TextStyle fDefaultTextStyle;
    TextAlign fTextAlign;
    TextDirection fTextDirection;
    size_t fLinesLimit;
    std::u16string fEllipsisUtf16;
    SkString fEllipsis;
    SkScalar fHeight;
    TextHeightBehavior fTextHeightBehavior;
    bool fHintingIsOn;
    bool fSubpixelIsOn = true;
    bool fCoreTextGlyphs = false;
    bool fCoreTextHorizontalPhases = false;
    SkScalar fLocalBaselineScale = 0;
    SkScalar fAdvanceRoundingScale = 0;
    bool fDeferOverlongWords = false;
    bool fAttachmentsMayGrow = false;
    bool fKeepOverlongWords = false;
    std::vector<SkScalar> fTextKitLineHeights;
    SkScalar fTextKitBaselineOffset = 0;
    std::vector<SkScalar> fParagraphGaps;
    std::vector<TextDirection> fParagraphDirections;
    bool fReplaceTabCharacters;
    SkScalar fTabInterval = 0;
    size_t fTabStopCount = 0;
    bool fFakeMissingFontStyles;
    bool fApplyRoundingHack = true;
    bool fLetterSpacingByCSSSpec = false;
    bool fWordSpacingByCSSSpec = false;
    bool fRenderSoftHyphens = false;
};
}  // namespace textlayout
}  // namespace skia

#endif  // ParagraphStyle_DEFINED
