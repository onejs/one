#include "text_transform.h"

#include <unicode/ustring.h>

#include <algorithm>

namespace peach_text {

std::u16string transformText(std::u16string text, int transform) {
    if (transform == 1 || transform == 2) {
        UErrorCode status = U_ZERO_ERROR;
        std::u16string out(text.size() * 3 + 1, 0);
        const int32_t length =
                transform == 1 ? u_strToUpper(out.data(), out.size(), text.data(), text.size(),
                                              "", &status)
                               : u_strToLower(out.data(), out.size(), text.data(), text.size(),
                                              "", &status);
        out.resize(length);
        return out;
    }
    if (transform != 3) return text;
    // the first ascii word character after a non word character, as /\b\w/
    const auto word = [](char16_t unit) {
        return (unit >= 'a' && unit <= 'z') || (unit >= 'A' && unit <= 'Z') ||
               (unit >= '0' && unit <= '9') || unit == '_';
    };
    for (size_t at = 0; at < text.size(); at++)
        if (text[at] >= 'a' && text[at] <= 'z' && (at == 0 || !word(text[at - 1])))
            text[at] -= 'a' - 'A';
    return text;
}

std::u16string paragraphText(std::u16string text) {
    text.erase(std::remove_if(text.begin(), text.end(),
                              [](char16_t unit) {
                                  return (unit >= 0x202a && unit <= 0x202e) ||
                                         (unit >= 0x2066 && unit <= 0x2069);
                              }),
               text.end());
    return text;
}

}  // namespace peach_text
