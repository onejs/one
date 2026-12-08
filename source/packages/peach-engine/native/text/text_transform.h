#pragma once

#include <string>

namespace peach_text {

// text_style.h textTransform codes: 1 uppercase, 2 lowercase, 3 capitalize
std::u16string transformText(std::u16string text, int transform);
// the bidi formatting controls skparagraph would shape as glyphs, removed
std::u16string paragraphText(std::u16string text);

}  // namespace peach_text
