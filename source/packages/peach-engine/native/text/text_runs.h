#pragma once

#include "font_extras.h"
#include "paragraph_program_writer.h"
#include "text_measurements.h"
#include "../image/symbol_metrics.h"
#include <array>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <unordered_set>
#include <vector>

namespace peach_text {
struct RunTypography {
    peach_paragraph_program::TextStyle base;
    bool systemFont = false, hasVariations = false, regularUprightAxes = false;
    double emojiLetterSpacing = 0, systemTracking = 0;
    int emojiWeight = 400;
    std::optional<int> fallbackWeight;
    std::optional<TextTightening> tightening;
};
struct RunPersonality {
    bool android = false, emojiCascade = true, nativeEmojiBitmaps = true;
    double scale = 3;
};
enum class RunKind { text, emoji, symbol, language };
struct TextRange { uint32_t start = 0, end = 0; };
struct SymbolPlaceholder {
    TextRange range;
    uint32_t codePoint = 0;
    double width = 0, height = 0, ascent = 0, fontSize = 14;
    // the scene slot of the text run the symbol takes its color from, or -1
    int32_t slot = -1;
};
struct FallbackRun {
    TextRange range;
    RunKind kind = RunKind::text;
    peach_paragraph_program::TextStyle style;
    bool styled = false, noKerning = false, keepsSystemMetrics = false;
    double spacing = 0;
    std::optional<SymbolPlaceholder> symbol;
};
struct TextRuns {
    std::u16string text;
    std::vector<FallbackRun> runs;
    std::vector<TextRange> emoji;
    std::vector<SymbolPlaceholder> symbols;
    int status = 0;
};
struct TextSymbolVector {
    struct Layer {
        std::string path;
        std::optional<std::array<float, 4>> color;
    };
    double y, height;
    std::vector<Layer> layers;
};
struct SymbolFact {
    double advance = 24;
    std::optional<peach_symbol_metrics::Drawing> image;
    std::shared_ptr<const TextSymbolVector> vector;
};
void installCascadeEmoji(std::vector<std::array<uint32_t, 2>> ranges);
void installSymbolFact(uint32_t codePoint, SymbolFact fact);
std::shared_ptr<const TextSymbolVector> textSymbolVector(uint32_t codePoint);
void resetSymbolFacts();
bool isEmojiTextSegment(std::u16string_view text);
bool isIosCascadeEmojiSegment(std::u16string_view text);
bool isEmojiGrapheme(std::u16string_view text, const RunPersonality& personality);
bool hasRegionalIndicator(std::u16string_view text);
bool isSfSymbol(uint32_t codePoint);
std::vector<TextRange> emojiGraphemes(const std::u16string& text,
                                      const RunPersonality& personality, int& status);
std::u16string normalizeTextForCanvasParagraph(std::u16string_view text);
double iosEmojiAdvance(double size, bool systemFont);
peach_paragraph_program::TextStyle emojiTextStyle(const RunTypography& typography,
                                                 const RunPersonality& personality);
SymbolPlaceholder symbolPlaceholder(uint32_t codePoint, double fontSize, double scale);
TextRuns buildTextRuns(const std::u16string& text, const RunTypography& typography,
                       const RunPersonality& personality, bool preserveBufferOffsets = false);
void addTextWithFallbackRuns(peach_paragraph_program::Writer& writer, const TextRuns& runs,
        size_t start = 0, std::span<const std::pair<size_t, double>> kerns = {});
struct TextResourceRequest {
    std::u16string text;
    int styles = 0;
    std::unordered_set<uint64_t> waiters;
};
class TextResourceRequestScope {
public:
    explicit TextResourceRequestScope(const TextResourceRequest& request);
    ~TextResourceRequestScope();
    TextResourceRequestScope(const TextResourceRequestScope&) = delete;
    TextResourceRequestScope& operator=(const TextResourceRequestScope&) = delete;

private:
    const TextResourceRequest* previous_;
};
const TextResourceRequest* activeTextResourceRequest();
SystemTextFace systemTextFace(const RunTypography& typography, const RunPersonality& personality);
void requestTextResources(const std::u16string& text, SystemTextFace face = {});
bool textResourcesPending();
std::vector<TextResourceRequest> takeTextResourceRequests();
std::optional<std::vector<TextResourceRequest>> takeAsciiAndEllipsisRequests();
double textRunsOperation(int operation, double* data);
}  // namespace peach_text
