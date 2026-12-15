#pragma once

#include <cstdint>
#include <span>

// how a laid out paragraph breaks past skparagraph's own breaks: push-out
// takes a line's last word down to a lone word below it, and a hyphenation
// locale cuts a word a line cannot hold at a pattern point. peach_scene_text
// operations 13 to 15 hand one record each.
//
// 13 starts a paragraph: data holds its pointer, attributed, its utf16 text as
// a pointer and length, the width, the flags below and the hyphenation
// factor. 14 answers a wanted candidate with the paragraph the host built from
// the candidate text (pointer, attributed, already laid out at the width); a
// null pointer resumes after the patterns arrive. both return status bits and,
// with kWant, the candidate text at data[1] and data[2] and a hyphenated
// line's range at data[3] and data[4] (both zero for push-out); otherwise
// data holds the layout width, the kept text and whether it changed.
// 15 installs the hyphenation patterns: a count, then each pattern length with
// its utf16 pointer and length
namespace peach_line_break {

enum Flag {
    kPushOut = 1, kRewrite = 2, kHyphenate = 4, kLocalePatterns = 8, kLaidOut = 16,
    // lays the paragraph out and writes the width it settled at to data[0]
    kLayoutOnly = 32,
    // returns whether a kept push-out paragraph still holds at the width
    kRelayout = 64,
};
enum Status { kWant = 1, kAccepted = 2, kNeedPatterns = 4, kUnmeasuredLocale = 8 };

double operation(int operation, double* data);
// replaces utf16 input with one break flag per utf16 offset.
void markHyphenationPoints(std::span<uint8_t> word);

}  // namespace peach_line_break
