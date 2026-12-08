#pragma once

#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "modules/skparagraph/include/FontCollection.h"
#include "modules/skparagraph/include/Paragraph.h"

// a plain paragraph rebuilt from the program it was built from, behind
// peach_scene_text operations 24 and 25. both take the paragraph first and
// return whether they wrote a program: its pointer and length at data[0], the
// utf16 text it holds at data[2], and for 24 its runs at data[4] as int32
// style, start and end triples with their count.
//
// 24 unwraps the last line a text box holds (data: text length, text offset
// y, content height, the built runs as triples and their count). 25 gives
// every text operation its slice of a replacement text of the same length
// (data: the utf16 text pointer and length)
namespace peach_text {

double paragraphEditOperation(int operation, double* data);

struct EditedParagraph {
    std::shared_ptr<skia::textlayout::Paragraph> paragraph;
    std::u16string text;
    // slot, start and end triples
    std::vector<int32_t> runs;
};

// the same two edits for a native caller; empty when the paragraph stays as built
std::optional<EditedParagraph> unwrapClippedLine(
        sk_sp<skia::textlayout::FontCollection> collection, skia::textlayout::Paragraph* paragraph,
        size_t textLength, double offsetY, double contentHeight, const std::vector<int32_t>& runs);
std::shared_ptr<skia::textlayout::Paragraph> replaceParagraphText(
        sk_sp<skia::textlayout::FontCollection> collection, skia::textlayout::Paragraph* paragraph,
        const std::u16string& text);

}  // namespace peach_text
