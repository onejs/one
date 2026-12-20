#pragma once

#include "../../native/core/peach_core.h"
#include <span>

namespace peach_text { struct WordFadeSpan; }
class SkFontMgr;
template <typename T> class sk_sp;

namespace peach_core_impl {
// one scan of the system fonts serves the painter and drawing; starting it when the library
// loads takes the scan off the first frame's path
void prepareAndroidFonts();
sk_sp<SkFontMgr> androidFonts();
void painterUseAndroidFonts(peach_core* core);
uint64_t painterAndroidTextRevision(peach_core* core, peach_node node);
bool painterApplyDrawnTextFade(peach_core* core, peach_node node,
    std::span<const peach_text::WordFadeSpan> fades);
}
