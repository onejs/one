#pragma once

#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "include/core/SkPicture.h"
#include "modules/skparagraph/include/FontCollection.h"
#include "modules/skparagraph/include/Paragraph.h"
#include "attributed_paragraph.h"
#include "text_ellipsis.h"
#include "text_runs.h"
#include "text_transform.h"
#include "typography.h"

// a text slot's paragraph, from its typography to a laid out skparagraph:
// the one build its paint and yoga's measurement share
namespace peach_text {

struct TextInsets {
    double top = 0, right = 0, bottom = 0, left = 0;
};

// what a text's paragraph is built and painted from, resolved once per paint
struct ParagraphInputs {
    // the transformed text the builder is given
    std::u16string text;
    Typography style;
    bool hasPills = false;
    double fontSize = 14;
    ParagraphLineHeight lineHeight;
    // a line leading spaces wrapped lines only; zero on a one line text
    double paragraphLeading = 0;
    double letterSpacing = 0;
    double leadingSystemTracking = 0;
    // where the paragraph origin sits against the content box, and the bias
    // overlays add back because glyph snapping does not move them
    double offsetX = 0, offsetY = 0, overlaySnapBias = 0;
    // the lines painted: the text's own limit, or the lines a short swiftui box holds
    int numberOfLines = 0, swiftLines = 0;
    Ellipsis ellipsize = Ellipsis::tail;
    bool wrapsClippedLine = false, pushOut = false, hyphenate = false, allowsTightening = false;
    std::string hyphenationLocale;
    double hyphenationFactor = 0;
    bool hasNestedText = false, attributed = false, clipToHostBounds = false;
    // skparagraph's direction of each paragraph, where they differ
    std::vector<uint32_t> directions;
    bool swiftPlaceholder = false;
    bool skipPairKerning = false;
    TextInsets pad;
    double width = 0, height = 0, rasterScale = 1;
    std::optional<double> fontScale;
    // every value a built paragraph depends on apart from its width
    std::string key;
};

// yoga's measurement asks for the paragraph before any box exists: at a
// font scale it is fitting, under a line limit, with no paint placement
struct MeasureRequest {
    std::optional<double> fontScale;
    int lineLimit = 0;
    // text that stands in for the slot's own; the scratch style (root -1) has no other
    const std::u16string* text = nullptr;
    bool flatText = false;
    // the props a scratch style is measured under
    int numberOfLines = 0;
    Ellipsis ellipsize = Ellipsis::tail;
    bool pushOut = false, allowsTightening = false;
};

ParagraphInputs paragraphInputs(int32_t root, double rasterScale,
                                const MeasureRequest* measure = nullptr);

// a layout pass measures one text under many proposals while its scene holds
// still, so inside this scope a text's measure inputs are resolved once per request
struct MeasureInputScope {
    MeasureInputScope();
    ~MeasureInputScope();
    MeasureInputScope(const MeasureInputScope&) = delete;
    MeasureInputScope& operator=(const MeasureInputScope&) = delete;
    TypographyCacheScope typography;
};

// names the outermost open scope, or 0 outside one, so other per-pass caches share its lifetime
uint64_t measureInputEpoch();

// the language a hyphenation factor without a locale breaks words in
void setPreferredLocale(std::string locale);

// a short swiftui box keeps `lines` lines of the paragraph `key` names
void capSwiftLines(int32_t root, const std::string& key, double width, double height, int lines);
void forgetSwiftLines(int32_t root);

struct ParagraphRun {
    int32_t slot = -1;
    uint32_t start = 0, end = 0;
    // the text element the run belongs to
    int32_t owner = -1;
};

struct EmojiBitmapRun {
    TextRange range;
    double fontSize;
    bool systemFont;
};

// an inline attachment's box against the paragraph origin
struct InlineEmbed {
    int32_t slot = -1;
    int placeholder = 0;
    double width = 0, height = 0, x = 0, y = 0;
    std::optional<double> topInset;
    // how far its lower edge stands over the baseline
    double lift = 0;
};

// an image marker a rich paragraph's decoration waits on
struct MarkerImage {
    size_t decoration = 0;
    std::string source;
};

struct BuiltParagraph {
    std::shared_ptr<skia::textlayout::Paragraph> paragraph;
    // the rich paragraph when the text is attributed; `paragraph` is null then
    std::shared_ptr<AttributedParagraph> attributed;
    std::vector<MarkerImage> markerImages;
    sk_sp<SkPicture> underlay;
    std::vector<float> lineShifts;
    // the text the paragraph holds, an ellipsis and attachment characters included
    std::u16string text;
    // each nested slot's range of that text
    std::vector<ParagraphRun> runs;
    std::vector<TextRange> emoji;
    std::vector<EmojiBitmapRun> bitmapEmojiRuns;
    std::vector<SymbolPlaceholder> symbols;
    std::vector<InlineEmbed> embeds;
    double layoutWidth = 0;
    int lineCount = 0;
    // the width an untruncated single line needs, when it fit
    std::optional<double> fitWidth;
    // the content height a clipped last line was unwrapped for
    std::optional<double> textKitFit;
    std::optional<double> baselineOffset;
    // the half tracking a tightened line's first glyph gives back
    double tighteningDelta = 0;
};

// an inline attachment a measured paragraph holds a placeholder for
struct MeasuredEmbed {
    int32_t slot = -1;
    double width = 0, height = 0;
    int placeholder = -1;
    double lift = 0;
};

// the paragraph yoga measures: the paint paragraph's shaping without its
// truncation rewrite, baseline or placement
struct MeasuredParagraph {
    std::shared_ptr<skia::textlayout::Paragraph> paragraph;
    std::shared_ptr<AttributedParagraph> attributed;
    // the text the paragraph holds once push-out or hyphenation rewrote it
    std::u16string text;
    std::vector<MeasuredEmbed> embeds;
    bool hasSymbols = false;
    // what a truncated line is shaped with
    ShapeStyle shape;
};

struct MeasureBuild {
    // the layout slot whose relayout rebuilds this paragraph's program, or -1
    int32_t preparedSlot = -1;
    uint32_t preparedRevision = 0;
    // a nested text without attachments rewrites its push-out text
    bool nestedRewrite = false;
};
MeasuredParagraph buildMeasureParagraph(int32_t root, double maxWidth, const ParagraphInputs& in,
                                        const MeasureBuild& options);

// the paragraph font collection, handed in once by the host that owns the fonts
void dropWidgetFontParagraphs(uintptr_t owner);
void setFontCollection(sk_sp<skia::textlayout::FontCollection> collection);
void bindLayoutFontProvider(uintptr_t provider);
sk_sp<SkTypeface> pictureAlias(const char* family, SkFontStyle style);
void setCssFontManager(sk_sp<SkFontMgr> manager, std::vector<std::string> families);
sk_sp<skia::textlayout::FontCollection> fontCollection();
#ifdef PEACH_GUEST
sk_sp<skia::textlayout::FontCollection> guestFontCollection();
#endif

// builds root's paragraph at a content width or returns the kept one, and
// moves the inputs' text offset to the paragraph's baseline offset
BuiltParagraph* ensureParagraph(int32_t root, double contentWidth, ParagraphInputs& inputs);
const BuiltParagraph* keptParagraph(int32_t root);
bool paragraphWaitingForFont(int32_t root);
// recycle keeps a plain paragraph for a slot with the same inputs to adopt
void releaseParagraph(int32_t root, bool recycle);
bool hasAnyParagraph();
void markParagraphWaitingForFont(uint64_t node);

enum ParagraphOperationFlag { kParagraphLines = 2, kParagraphPeek = 4 };

// peach_scene_text operations 34 and 35 on a text slot. 34 builds its
// paragraph (data: content width, raster scale, the host font collection
// pointer or 0, the flags above; NaN uses the slot's content width or platform
// scale; a peek reads the kept paragraph without building) and returns whether
// one stands, writing the paragraph pointer
// (the rich one when attributed), the text offset x and y, the overlay snap
// bias, the layout width, the line count, the tightening delta, the padding as
// top, right, bottom and left, the utf16 text pointer and length, the font
// size, whether it is rich, its height, the textkit fit height or NaN, the
// lines json pointer and length, a hash of its inputs and the content width it
// was laid out for.
// kParagraphLines also reads painted inline text. that receipt writes the
// text and line records with zero offsets and no paragraph pointer. each line
// holds its text range and box with baseline; inline runs include their
// painted decoration mask after the slot and text range.
// 35 releases it, recycling a plain one when data[0] is set
double paragraphBuildOperation(int32_t slot, int operation, double* data);

// whether a native view draws this text and places its children itself
bool placesOwnChildren(uint64_t node);

}  // namespace peach_text
