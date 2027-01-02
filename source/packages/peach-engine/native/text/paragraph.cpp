#include "include/core/SkColor.h"
#include "attributed_paragraph.h"
#ifndef PEACH_STANDALONE_CORE
#include "font_extras.h"
#include "paragraph_style.h"
#endif
#include "paragraph_build.h"
#include "paragraph_edit.h"
#include "paragraph_program_reader.h"
#include "../pointer_lane.h"
#include "include/core/SkFontArguments.h"
#include "include/core/SkTypeface.h"
#include "modules/skparagraph/include/ParagraphBuilder.h"
#include "modules/skunicode/include/SkUnicode_icu.h"
#include "../text-data/icu-data.h"
#include "../core/paragraph_program.h"
#include "../layout/layout.h"
#include <algorithm>
#include <cstring>
#include <emscripten/emscripten.h>
#include <limits>

namespace {
namespace para = skia::textlayout;

#ifndef PEACH_STANDALONE_CORE
peach_text::SystemTextFace importedTextFace(const para::TextStyle& style) {
    for (const auto& family : style.getFontFamilies())
        if (const auto face = peach_text::pingFangFamilyFace({family.c_str(), family.size()}); face.weight) return face;
    const auto face = style.getFontStyle();
    const bool regular = style.getFontSize() < 20 && face.weight() == SkFontStyle::kNormal_Weight &&
        face.slant() == SkFontStyle::kUpright_Slant;
    return {regular ? 400 : 0, false};
}
void demandImportedTextFonts(std::u16string_view text, const para::TextStyle& style) {
    if (!peach_text::lazyFontScope()) return;
    if (!std::any_of(text.begin(), text.end(), [](char16_t unit) { return unit >= 0x80; })) return;
    const bool android = peach_text::textPlatform().android;
    peach_text::demandNativeTextFonts(text, android, importedTextFace(style).style());
}
#endif

struct Reader {
    const uint8_t* bytes;
    uint32_t size;
    uint32_t offset = 16;
    bool valid = true;
    int status = 0;
    uint32_t alignOffset = 0;

    uint32_t word() {
        if (offset > size || size - offset < 4) { valid = false; return 0; }
        uint32_t value;
        std::memcpy(&value, bytes + offset, 4);
        offset += 4;
        return value;
    }
    float scalar() {
        uint32_t bits = word();
        float value;
        std::memcpy(&value, &bits, 4);
        return value;
    }
    double precise() {
        const uint64_t lo = word(), hi = word();
        const uint64_t bits = lo | hi << 32;
        double value;
        std::memcpy(&value, &bits, 8);
        return value;
    }
    uint32_t count() {
        const uint32_t value = word();
        if (offset > size || value > (size - offset) / 4) { valid = false; return 0; }
        return value;
    }
    SkString string() {
        const uint32_t length = word();
        if (!valid || length > size - offset || length > std::numeric_limits<int32_t>::max()) {
            valid = false; return SkString();
        }
        SkString value(reinterpret_cast<const char*>(bytes + offset), length);
        const uint64_t end = uint64_t(offset) + ((uint64_t(length) + 3) & ~uint64_t(3));
        if (end > size) { valid = false; return SkString(); }
        offset = static_cast<uint32_t>(end);
        return value;
    }
    SkString text() {
        auto value = string();
        if (valid && !status) status = peach_text_require_utf8(value.c_str(), value.size());
        return value;
    }
    std::u16string utf16() {
        const uint32_t length = word();
        if (!valid || length > (size - offset) / 2 || length > INT32_MAX) {
            valid = false; return {};
        }
        std::u16string value(length, 0);
        std::memcpy(value.data(), bytes + offset, length * 2);
        const uint64_t end = uint64_t(offset) + ((uint64_t(length) * 2 + 3) & ~uint64_t(3));
        if (end > size) { valid = false; return {}; }
        offset = end;
        if (!status) status = peach_text_require_utf16(value.data(), length);
        return value;
    }
    std::vector<SkString> fontFamilies() {
        const uint32_t length = count();
        std::vector<SkString> values;
        for (uint32_t i = 0; i < length && valid; ++i) values.push_back(string());
#ifndef PEACH_STANDALONE_CORE
        if (valid && peach_text::lazyFontScope()) {
            const bool android = peach_text::textPlatform().android;
            const auto& extras = peach_text::fontExtras();
            if (android && !values.empty())
                peach_text::notePendingRobotoFont({values.front().c_str(), values.front().size()}, true);
            for (const auto& family : values) {
                const std::string_view view(family.c_str(), family.size());
                if (!android) peach_text::notePendingRobotoFont(view, false);
                if (view.empty() || view == "SF Pro" || view == "SootSimEmojiMetrics") continue;
                if (!android && view == "SF Pro Variant") {
                    peach_text::requestSystemCompanion(peach_text::ExtraFace::variant);
                    if (extras.states[static_cast<size_t>(peach_text::ExtraFace::variant)] ==
                        peach_text::FontLoadState::loading)
                        peach_text::notePendingSystemFont();
                    continue;
                }
                extras.features(std::string(view), std::nullopt, std::nullopt, {}, false, false,
                                android, peach_text::requestSystemCompanion,
                                peach_text::requestSystemNamed, peach_text::notePendingSystemFont);
            }
        }
#endif
        return values;
    }
    SkColor4f color() {
        const float r = scalar(), g = scalar(), b = scalar(), a = scalar();
        return {r, g, b, a};
    }
    SkFontStyle font() {
        const int weight = word(), width = word(), slant = word();
        return SkFontStyle(weight, width, static_cast<SkFontStyle::Slant>(slant));
    }
    para::TextStyle textStyle(peach_paragraph_program::TextStyle* record = nullptr) {
        para::TextStyle style;
        const auto ink = color();
        style.setColor(ink.toSkColor());
        if (record) record->color = {ink.fR, ink.fG, ink.fB, ink.fA};
        if (word()) { SkPaint paint; const auto c = color(); paint.setColor4f(c); style.setForegroundColor(paint); if (record) record->foreground = {c.fR, c.fG, c.fB, c.fA}; }
        if (word()) { SkPaint paint; const auto c = color(); paint.setColor4f(c); style.setBackgroundColor(paint); if (record) record->background = {c.fR, c.fG, c.fB, c.fA}; }
        style.setDecoration(static_cast<para::TextDecoration>(word()));
        const float thickness = scalar();
        if (record) record->decorationThickness = thickness;
        if (thickness != 0) style.setDecorationThicknessMultiplier(thickness);
        if (word()) { const auto c = color(); style.setDecorationColor(c.toSkColor()); if (record) record->decorationColor = {c.fR, c.fG, c.fB, c.fA}; }
        style.setDecorationStyle(static_cast<para::TextDecorationStyle>(word()));
        style.setTextBaseline(static_cast<para::TextBaseline>(word()));
        const float size = scalar(), spacing = scalar(), wordSpacing = scalar(), height = scalar();
        if (record) { record->fontSize = size; record->letterSpacing = spacing; record->wordSpacing = wordSpacing; record->heightMultiplier = height; }
        if (size != -1) style.setFontSize(size);
        if (spacing != 0) style.setLetterSpacing(spacing);
        if (wordSpacing != 0) style.setWordSpacing(wordSpacing);
        if (height != -1) { style.setHeight(height); style.setHeightOverride(true); }
        const auto flags = word();
        style.setHalfLeading(flags & 1);
        style.setAndroidLinearText(flags & 2);
        style.setFontStyle(font());
        auto locale = string();
        if (!locale.isEmpty()) style.setLocale(locale);
        auto families = fontFamilies();
#ifndef PEACH_STANDALONE_CORE
        if (valid && peach_text::lazyFontScope() &&
            style.getFontStyle().slant() != SkFontStyle::kUpright_Slant) {
            const std::string primary = families.empty()
                    ? std::string()
                    : std::string(families.front().c_str(), families.front().size());
            peach_text::fontExtras().italic(true, primary, peach_text::textPlatform().android,
                                            peach_text::requestSystemCompanion,
                                            peach_text::notePendingSystemFont);
        }
#endif
        if (record) for (const auto& family : families) record->families.emplace_back(family.c_str(), family.size());
        if (!families.empty()) style.setFontFamilies(std::move(families));
        const uint32_t shadows = count();
        for (uint32_t i = 0; i < shadows && valid; ++i) {
            auto c = color();
            const float x = scalar(), y = scalar(), blur = scalar();
            style.addShadow(para::TextShadow(c.toSkColor(), SkPoint::Make(x, y), blur));
            if (record) record->shadows.push_back({{c.fR, c.fG, c.fB, c.fA}, x, y, blur});
        }
        const uint32_t features = count();
        for (uint32_t i = 0; i < features && valid; ++i) {
            auto name = string();
            const int value = word();
            if (name.size() != 4) valid = false;
            else style.addFontFeature(name, value);
            if (record) record->features.push_back({std::string(name.c_str(), name.size()), static_cast<uint32_t>(value)});
        }
        const uint32_t variations = count();
        std::vector<SkFontArguments::VariationPosition::Coordinate> coordinates;
        for (uint32_t i = 0; i < variations && valid; ++i) {
            auto axis = string();
            const float value = scalar();
            if (record) record->variations.push_back({std::string(axis.c_str(), axis.size()), value});
            if (axis.size() == 4) coordinates.push_back({SkSetFourByteTag(axis[0], axis[1], axis[2], axis[3]), value});
        }
        if (!coordinates.empty()) {
            SkFontArguments::VariationPosition position{coordinates.data(), static_cast<int>(coordinates.size())};
            style.setFontArguments(SkFontArguments().setVariationDesignPosition(position));
        }
        const float baselineShift = scalar();
        if (record) {
            record->baselineShift = baselineShift;
            record->decoration = style.getDecorationType();
            record->decorationStyle = static_cast<uint32_t>(style.getDecorationStyle());
            record->baseline = static_cast<uint32_t>(style.getTextBaseline());
            record->halfLeading = style.getHalfLeading();
            record->androidLinearText = style.androidLinearText();
            const auto face = style.getFontStyle();
            record->font = {static_cast<uint32_t>(face.weight()), static_cast<uint32_t>(face.width()), static_cast<uint32_t>(face.slant())};
            record->locale = std::string(locale.c_str(), locale.size());
        }
        if (baselineShift != 0) style.setBaselineShift(baselineShift);
        return style;
    }
    para::ParagraphStyle paragraphStyle(peach_paragraph_program::ParagraphStyle* record = nullptr) {
        para::ParagraphStyle style;
        const uint32_t flags = word();
        if (flags & 1) style.turnHintingOff();
        if (flags & 2) style.turnSubpixelOff();
        style.setCoreTextGlyphs(flags & 4);
        style.setCoreTextHorizontalPhases(flags & 8);
        style.setDeferOverlongWords(flags & 16);
        style.setReplaceTabCharacters(flags & 32);
        style.setApplyRoundingHack(flags & 64);
        style.setAttachmentsMayGrow(flags & 128);
        style.setRenderSoftHyphens(flags & 512);
        const float localScale = scalar(), advanceScale = scalar();
        style.setLocalBaselineScale(localScale);
        style.setAdvanceRoundingScale(advanceScale);
        // ios has twelve stops 28pt apart; android has one every 20 physical pixels
        if (flags & 256) advanceScale > 0 ? style.setTabStops(20 / advanceScale, 0) : style.setTabStops(28, 12);
        if (record) { record->localBaselineScale = localScale; record->advanceRoundingScale = advanceScale; }
        const float baseline = scalar();
        const uint32_t lines = count();
        std::vector<SkScalar> heights;
        for (uint32_t i = 0; i < lines && valid; ++i) heights.push_back(scalar());
        if (record) { record->textKitBaselineOffset = baseline; record->textKitLineHeights = heights; }
        if (lines) { style.setTextKitLineHeights(std::move(heights)); style.setTextKitBaselineOffset(baseline); }
        std::vector<SkScalar> gaps;
        for (uint32_t i = 0, size = count(); i < size && valid; ++i) gaps.push_back(scalar());
        if (record) record->paragraphGaps = gaps;
        style.setParagraphGaps(std::move(gaps));
        std::vector<para::TextDirection> directions;
        for (uint32_t i = 0, size = count(); i < size && valid; ++i) directions.push_back(static_cast<para::TextDirection>(word()));
        style.setParagraphDirections(std::move(directions));
        const auto ellipsis = text();
        style.setEllipsis(ellipsis);
        if (record) record->ellipsis = std::string(ellipsis.c_str(), ellipsis.size());
        const float height = scalar();
        if (record) record->heightMultiplier = height;
        if (height != -1) style.setHeight(height);
        const uint32_t maxLines = word();
        if (record) record->maxLines = maxLines;
        if (maxLines) style.setMaxLines(maxLines);
        alignOffset = offset;
        style.setTextAlign(static_cast<para::TextAlign>(word()));
        style.setTextDirection(static_cast<para::TextDirection>(word()));
        style.setTextHeightBehavior(static_cast<para::TextHeightBehavior>(word()));
        style.setTextStyle(textStyle(record ? &record->textStyle : nullptr));
        para::StrutStyle strut;
        auto families = fontFamilies();
        if (!families.empty()) strut.setFontFamilies(std::move(families));
        strut.setFontStyle(font());
        const float size = scalar(), strutHeight = scalar();
        if (size != -1) strut.setFontSize(size);
        if (strutHeight != -1) { strut.setHeight(strutHeight); strut.setHeightOverride(true); }
        strut.setHalfLeading(word() != 0);
        const float leading = scalar();
        if (leading != 0) strut.setLeading(leading);
        strut.setStrutEnabled(word() != 0);
        strut.setForceStrutHeight(word() != 0);
        if (record) {
            record->textHeightBehavior = static_cast<uint32_t>(style.getTextHeightBehavior());
            for (const auto& family : strut.getFontFamilies()) record->strut.families.emplace_back(family.c_str(), family.size());
            const auto face = strut.getFontStyle();
            record->strut.font = {static_cast<uint32_t>(face.weight()), static_cast<uint32_t>(face.width()), static_cast<uint32_t>(face.slant())};
            record->strut.fontSize = size;
            record->strut.heightMultiplier = strutHeight;
            record->strut.halfLeading = strut.getHalfLeading();
            record->strut.leading = leading;
            record->strut.enabled = strut.getStrutEnabled();
            record->strut.forceHeight = strut.getForceStrutHeight();
            record->textAlign = static_cast<uint32_t>(style.getTextAlign());
            record->textDirection = static_cast<uint32_t>(style.getTextDirection());
            record->disableHinting = flags & 1;
            record->disableSubpixel = flags & 2;
            record->coreTextGlyphs = flags & 4;
            record->coreTextHorizontalPhases = flags & 8;
            record->deferOverlongWords = flags & 16;
            record->replaceTabCharacters = flags & 32;
            record->applyRoundingHack = flags & 64;
            record->attachmentsMayGrow = flags & 128;
            record->platformTabStops = flags & 256;
            record->renderSoftHyphens = flags & 512;
        }
        style.setStrutStyle(std::move(strut));
        return style;
    }
};

struct Operation {
    uint32_t kind;
    para::TextStyle style;
    SkString text;
    para::PlaceholderStyle placeholder;
};

struct PreparedParagraph {
    sk_sp<para::FontCollection> collection;
    para::ParagraphStyle style;
    std::vector<Operation> operations;

    std::unique_ptr<para::Paragraph> build() const {
        auto builder = para::ParagraphBuilder::make(style, collection, SkUnicodes::ICU::Make());
        for (const auto& op : operations) {
            if (op.kind == 1) builder->pushStyle(op.style);
            else if (op.kind == 2) builder->addText(op.text.c_str(), op.text.size());
            else if (op.kind == 3) builder->pop();
            else builder->addPlaceholder(op.placeholder);
        }
        return builder->Build();
    }
};

std::shared_ptr<para::Paragraph> makeParagraph(sk_sp<para::FontCollection> collection,
                                              uintptr_t pointer, uint32_t length, int32_t slot, uint32_t revision) {
    if (!pointer || length < 16) return nullptr;
    auto* bytes = reinterpret_cast<uint8_t*>(pointer);
    uint32_t header[4];
    std::memcpy(header, bytes, 16);
    int status = -1;
    std::memcpy(bytes + 12, &status, 4);
    if (header[0] != 0x50504731 || header[1] != length || header[2] > length / 4) return nullptr;
    Reader reader{bytes, length};
    auto style = reader.paragraphStyle();
    std::vector<Operation> operations;
#ifndef PEACH_STANDALONE_CORE
    std::vector<para::TextStyle> styleStack{style.getTextStyle()};
#endif
    for (uint32_t i = 0; i < header[2] && reader.valid; ++i) {
        Operation op;
        op.kind = reader.word();
        if (op.kind == 1) {
            op.style = reader.textStyle();
#ifndef PEACH_STANDALONE_CORE
            styleStack.push_back(op.style);
#endif
        } else if (op.kind == 2) {
            op.text = reader.text();
#ifndef PEACH_STANDALONE_CORE
            if (reader.valid && peach_text::lazyFontScope() &&
                std::any_of(op.text.c_str(), op.text.c_str() + op.text.size(),
                            [](char c) { return static_cast<unsigned char>(c) >= 0x80; })) {
                const auto utf16 = SkUnicode::convertUtf8ToUtf16(op.text);
                demandImportedTextFonts(utf16, styleStack.back());
            }
#endif
        } else if (op.kind == 4) {
            const float width = reader.scalar(), height = reader.scalar();
            auto alignment = static_cast<para::PlaceholderAlignment>(reader.word());
            auto baseline = static_cast<para::TextBaseline>(reader.word());
            const float offset = reader.scalar();
            op.placeholder = para::PlaceholderStyle(width, height, alignment, baseline, offset);
        } else if (op.kind == 3) {
#ifndef PEACH_STANDALONE_CORE
            if (styleStack.size() > 1) styleStack.pop_back();
#endif
        } else reader.valid = false;
        operations.push_back(std::move(op));
    }
    // preflight every input before a builder can create unicode iterators.
    if (!reader.valid || reader.offset != length) return nullptr;
    status = reader.status;
    std::memcpy(bytes + 12, &status, 4);
    if (status) return nullptr;
    PreparedParagraph inputs{std::move(collection), std::move(style), std::move(operations)};
    // the program stays with the paragraph while it lives, so a paint that
    // places it can publish what it was built from
    std::shared_ptr<para::Paragraph> paragraph(inputs.build().release(), [](para::Paragraph* built) {
        peach_paragraph_program::forget(built);
        delete built;
    });
    peach_paragraph_program::remember(paragraph.get(), bytes, length);
    if (slot >= 0) {
        auto prepared = std::make_shared<PreparedParagraph>(std::move(inputs));
        peach_layout::prepareParagraph(slot, revision, [prepared]() { return prepared->build(); });
    }
    return paragraph;
}

// what a rebuilt paragraph adds to its text at a source offset: a hard break
// (replacing `skip` units a wrap traded for it), or a spacer that holds a
// line at its alignment offset
struct Edit { uint32_t at, skip; bool spacer; float width; };
struct Run { int32_t style; uint32_t start, end; };

struct Rebuilt {
    std::vector<uint8_t> bytes;
    std::u16string text;
    std::vector<int32_t> runs;
    uint32_t operations = 0;

    void raw(const void* data, size_t length) {
        const auto* from = static_cast<const uint8_t*>(data);
        bytes.insert(bytes.end(), from, from + length);
    }
    void word(uint32_t value) { raw(&value, 4); }
    void scalar(float value) { raw(&value, 4); }
    void add(const std::u16string& value) {
        text += value;
        const SkString utf8 = SkUnicode::convertUtf16ToUtf8(value);
        word(2);
        word(static_cast<uint32_t>(utf8.size()));
        raw(utf8.c_str(), utf8.size());
        bytes.resize((bytes.size() + 3) & ~size_t(3));
        ++operations;
    }
};

// replays a program's operations, splicing the edits into its text or giving
// each text operation its slice of `replacement`
bool rebuild(const std::vector<uint8_t>& program, const std::u16string* replacement,
             const std::vector<Edit>& edits, bool unwrapped, const std::vector<Run>& sourceRuns,
             Rebuilt& out) {
    uint32_t header[4];
    if (program.size() < 16) return false;
    std::memcpy(header, program.data(), 16);
    Reader reader{program.data(), static_cast<uint32_t>(program.size())};
    reader.paragraphStyle();
    if (!reader.valid) return false;
    out.raw(program.data(), reader.offset);
    // an unwrapped line starts at the box edge whatever the alignment; the
    // lines above keep theirs as leading spacers
    if (unwrapped) {
        const uint32_t left = static_cast<uint32_t>(para::TextAlign::kLeft);
        std::memcpy(out.bytes.data() + reader.alignOffset, &left, 4);
    }
    struct AppliedEdit { uint32_t at; bool spacer; };
    std::vector<AppliedEdit> applied;
    uint32_t offset = 0;
    size_t next = 0;
    for (uint32_t index = 0; index < header[2] && reader.valid; ++index) {
        const uint32_t start = reader.offset;
        const uint32_t kind = reader.word();
        if (kind == 2) {
            std::u16string value = SkUnicode::convertUtf8ToUtf16(reader.string());
            if (replacement)
                value = offset < replacement->size() ? replacement->substr(offset, value.size())
                                                     : std::u16string();
            size_t used = 0;
            while (used < value.size()) {
                while (next < edits.size() && edits[next].at <= offset) {
                    const Edit& edit = edits[next++];
                    if (edit.spacer) {
                        out.word(4);
                        out.scalar(edit.width);
                        out.scalar(0);
                        out.word(static_cast<uint32_t>(para::PlaceholderAlignment::kBaseline));
                        out.word(static_cast<uint32_t>(para::TextBaseline::kAlphabetic));
                        out.scalar(0);
                        ++out.operations;
                        out.text += u'\ufffc';
                    } else {
                        out.add(u"\n");
                    }
                    if (!sourceRuns.empty() && edit.skip == 0)
                        applied.push_back({offset, edit.spacer});
                    used = std::min(value.size(), used + edit.skip);
                    offset += edit.skip;
                }
                const size_t count = next < edits.size()
                        ? std::min<size_t>(value.size() - used, edits[next].at - offset)
                        : value.size() - used;
                if (count) out.add(value.substr(used, count));
                used += count;
                offset += static_cast<uint32_t>(count);
            }
            continue;
        }
        if (kind == 1) reader.textStyle();
        else if (kind == 4) for (int lane = 0; lane < 5; ++lane) reader.word();
        else if (kind != 3) return false;
        out.raw(program.data() + start, reader.offset - start);
        ++out.operations;
    }
    if (!reader.valid) return false;
    out.runs.reserve(sourceRuns.size() * 3);
    for (const auto& run : sourceRuns) {
        if (run.style < 0) continue;
        const uint32_t srcEnd = std::min(run.end, offset);
        if (run.start >= srcEnd) continue;
        auto it = std::lower_bound(applied.begin(), applied.end(), run.start,
                [](const AppliedEdit& edit, uint32_t pos) { return edit.at < pos; });
        uint32_t shift = static_cast<uint32_t>(it - applied.begin());
        uint32_t start = run.start + shift;
        const auto emit = [&](uint32_t end) {
            if (end > start)
                out.runs.insert(out.runs.end(),
                                {run.style, static_cast<int32_t>(start), static_cast<int32_t>(end)});
        };
        for (; it != applied.end() && it->at < srcEnd; ++it) {
            if (it->spacer) {
                emit(it->at + shift);
                start = it->at + shift + 1;
            }
            ++shift;
        }
        emit(srcEnd + shift);
    }
    const uint32_t length = static_cast<uint32_t>(out.bytes.size()), status = 0;
    std::memcpy(out.bytes.data() + 4, &length, 4);
    std::memcpy(out.bytes.data() + 8, &out.operations, 4);
    std::memcpy(out.bytes.data() + 12, &status, 4);
    return true;
}

}

// NSTextContainer applies its lineBreakMode to the last line fragment it
// holds, and react native sets clipping there unless numberOfLines picks an
// ellipsis: that line takes the rest of its paragraph unwrapped, from the
// content box's leading edge whatever the alignment, and the box cuts it
// mid-glyph. the edits make the soft wraps before that line hard and keep each
// earlier line at its aligned offset, so the paragraph lays out unwrapped left
// to right with every earlier line kept; a last fitting line that ends its
// paragraph leaves the paragraph as built.
double peach_text::paragraphEditOperation(int operation, double* data) {
    static Rebuilt rebuilt;
    auto* paragraph = peach::lanePointer<para::Paragraph>(data[0]);
    const auto* program = peach_paragraph_program::remembered(paragraph);
    if (!program) return 0;
    std::vector<Edit> edits;
    std::vector<Run> runs;
    std::u16string replacement;
    if (operation == 24) {
        std::vector<para::LineMetrics> lines;
        paragraph->getLineMetrics(lines);
        const double offsetY = data[2], contentHeight = data[3];
        int last = lines.empty() ? -1 : 0;
        while (last + 1 < static_cast<int>(lines.size()) &&
               offsetY + lines[last + 1].fBaseline + lines[last + 1].fDescent <= contentHeight + 0.01)
            ++last;
        if (last < 0 || lines[last].fHardBreak || lines[last].fEndIndex >= data[1]) return 0;
        for (int index = 0; index < last; ++index) {
            const auto& line = lines[index];
            if (line.fLeft > 0.01)
                edits.push_back({static_cast<uint32_t>(line.fStartIndex), 0, true,
                                 static_cast<float>(line.fLeft)});
            if (line.fHardBreak) continue;
            // a wrap at a space trades the space for the break; any other
            // wrap inserts one
            const bool trailingSpace = line.fEndExcludingWhitespaces < line.fEndIndex;
            edits.push_back({static_cast<uint32_t>(line.fEndIndex - (trailingSpace ? 1 : 0)),
                             trailingSpace ? 1u : 0u, false, 0});
        }
        const auto* triples = peach::lanePointer<int32_t>(data[4]);
        for (int index = 0; index < static_cast<int>(data[5]); ++index)
            runs.push_back({triples[index * 3], static_cast<uint32_t>(triples[index * 3 + 1]),
                            static_cast<uint32_t>(triples[index * 3 + 2])});
    } else {
        replacement.assign(peach::lanePointer<char16_t>(data[1]), static_cast<size_t>(data[2]));
    }
    rebuilt = Rebuilt{};
    if (!rebuild(*program, operation == 24 ? nullptr : &replacement, edits, operation == 24, runs,
                 rebuilt))
        return 0;
    data[0] = peach::pointerLane(rebuilt.bytes.data());
    data[1] = static_cast<double>(rebuilt.bytes.size());
    data[2] = peach::pointerLane(rebuilt.text.data());
    data[3] = static_cast<double>(rebuilt.text.size());
    data[4] = peach::pointerLane(rebuilt.runs.data());
    data[5] = static_cast<double>(rebuilt.runs.size() / 3);
    return 1;
}

namespace {
std::optional<peach_text::EditedParagraph> edited(sk_sp<para::FontCollection> collection,
                                                  int operation, double* data) {
    if (!peach_text::paragraphEditOperation(operation, data)) return std::nullopt;
    peach_text::EditedParagraph out;
    out.text.assign(peach::lanePointer<char16_t>(data[2]), static_cast<size_t>(data[3]));
    const auto* runs = peach::lanePointer<int32_t>(data[4]);
    out.runs.assign(runs, runs + static_cast<size_t>(data[5]) * 3);
    out.paragraph = makeParagraph(std::move(collection),
                                  reinterpret_cast<uintptr_t>(peach::lanePointer<uint8_t>(data[0])),
                                  static_cast<uint32_t>(data[1]), -1, 0);
    if (!out.paragraph) return std::nullopt;
    return out;
}
}  // namespace

std::optional<peach_text::EditedParagraph> peach_text::unwrapClippedLine(
        sk_sp<para::FontCollection> collection, para::Paragraph* paragraph, size_t textLength,
        double offsetY, double contentHeight, const std::vector<int32_t>& runs) {
    double data[6] = {peach::pointerLane(paragraph), static_cast<double>(textLength), offsetY,
                      contentHeight, peach::pointerLane(runs.data()),
                      static_cast<double>(runs.size() / 3)};
    return edited(std::move(collection), 24, data);
}

std::shared_ptr<para::Paragraph> peach_text::replaceParagraphText(
        sk_sp<para::FontCollection> collection, para::Paragraph* paragraph,
        const std::u16string& text) {
    double data[6] = {peach::pointerLane(paragraph), peach::pointerLane(text.data()),
                      static_cast<double>(text.size()), 0, 0, 0};
    auto out = edited(std::move(collection), 25, data);
    return out ? std::move(out->paragraph) : nullptr;
}

std::optional<peach_paragraph_program::ParagraphStyle> peach_paragraph_program::readStyle(
        const uint8_t* bytes, size_t length) {
    if (!bytes || length < 16 || length > UINT32_MAX) return {};
    uint32_t header[2];
    std::memcpy(header, bytes, sizeof(header));
    if (header[0] != 0x50504731 || header[1] != length) return {};
    Reader reader{bytes, static_cast<uint32_t>(length)};
    peach_paragraph_program::ParagraphStyle record;
    reader.paragraphStyle(&record);
    if (!reader.valid || reader.status) return {};
    return record;
}

std::shared_ptr<para::Paragraph> peach_text::buildProgram(
    sk_sp<para::FontCollection> collection, const uint8_t* program, size_t length, int* status) {
    std::vector<uint8_t> bytes(program, program + length);
    auto paragraph = makeParagraph(std::move(collection), reinterpret_cast<uintptr_t>(bytes.data()),
                         static_cast<uint32_t>(length), -1, 0);
    if (status && length >= 16) std::memcpy(status, bytes.data() + 12, 4);
    return paragraph;
}

std::shared_ptr<para::Paragraph> peach_text::buildHostProgram(
    sk_sp<para::FontCollection> collection, uint8_t* program, uint32_t length, int32_t slot,
    uint32_t revision) {
    if (!program || length < 16) return nullptr;
    // the builder shapes against the collection the host last built with
    peach_text::setFontCollection(collection);
    return makeParagraph(std::move(collection), reinterpret_cast<uintptr_t>(program), length, slot,
                         revision);
}

std::unique_ptr<peach_text::AttributedParagraph> peach_text::readAttributedParagraph(
    sk_sp<para::FontCollection> collection, uintptr_t pointer, uint32_t length,
    std::string ellipsize, AttributedParagraph::GraphemeBoundaries boundaries) {
    if (!pointer || length < 16) return nullptr;
    auto* bytes = reinterpret_cast<uint8_t*>(pointer);
    uint32_t header[4];
    std::memcpy(header, bytes, 16);
    int status = -1;
    std::memcpy(bytes + 12, &status, 4);
    if (header[0] != 0x50504731 || header[1] != length || header[2] > length / 4) return nullptr;
    Reader reader{bytes, length};
    auto style = reader.paragraphStyle();
    std::vector<para::TextStyle> stack{style.getTextStyle()};
    ParagraphAttributes attributes, empty;
    std::u16string text;
    std::vector<AttributedRun> runs;
    for (uint32_t index = 0; index < header[2] && reader.valid; ++index) {
        const auto kind = reader.word();
        if (kind == 1) stack.push_back(reader.textStyle());
        else if (kind == 3) { if (stack.size() <= 1) reader.valid = false; else stack.pop_back(); }
        else if (kind == 5) {
            attributes.style = reader.word();
            for (double* value : {&attributes.firstIndent, &attributes.headIndent, &attributes.tailIndent,
                                  &attributes.minimumHeight, &attributes.maximumHeight, &attributes.heightMultiple,
                                  &attributes.lineSpacing, &attributes.spacing, &attributes.spacingBefore})
                *value = reader.precise();
            attributes.align = static_cast<int32_t>(reader.word());
            if (!reader.word()) empty = attributes;
        } else if (kind == 6 || kind == 4) {
            const auto start = static_cast<uint32_t>(text.size());
            std::optional<para::PlaceholderStyle> placeholder;
            if (kind == 6) {
                const auto value = reader.utf16();
                if (value.empty()) continue;
#ifndef PEACH_STANDALONE_CORE
                if (reader.valid) demandImportedTextFonts(value, stack.back());
#endif
                text += value;
                empty = attributes;
            } else {
                const float width = reader.scalar(), height = reader.scalar();
                const auto alignment = static_cast<para::PlaceholderAlignment>(reader.word());
                const auto baseline = static_cast<para::TextBaseline>(reader.word());
                placeholder = para::PlaceholderStyle(width, height, alignment, baseline, reader.scalar());
                text += u'\ufffc';
            }
            runs.push_back({start, static_cast<uint32_t>(text.size()), stack.back(), attributes, placeholder});
        } else reader.valid = false;
    }
    if (!reader.valid || reader.offset != length) return nullptr;
    status = reader.status;
    std::memcpy(bytes + 12, &status, 4);
    if (status) return nullptr;
    auto paragraph = std::make_unique<AttributedParagraph>(std::move(collection), std::move(style),
        std::move(text), std::move(runs), empty, std::move(ellipsize), std::move(boundaries));
    peach_paragraph_program::remember(paragraph.get(), bytes, length);
    return paragraph;
}

