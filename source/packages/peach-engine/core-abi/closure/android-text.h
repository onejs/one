#pragma once

#include "../../native/core/peach_core.h"
#include <span>

namespace peach_text { struct WordFadeSpan; }

namespace peach_core_impl {
void painterUseAndroidFonts(peach_core* core);
uint64_t painterAndroidTextRevision(peach_core* core, peach_node node);
bool painterApplyDrawnTextFade(peach_core* core, peach_node node,
    std::span<const peach_text::WordFadeSpan> fades);
}
