#pragma once

#include "../../native/core/peach_core.h"
#include <span>
#include <string_view>

namespace peach_text { struct WordFadeSpan; }
struct AAssetManager;
class SkData;
class SkFontMgr;
template <typename T> class sk_sp;

namespace peach_core_impl {
// the system fonts the painter and drawing share
sk_sp<SkFontMgr> androidFonts();
// a file of the app's, read in place from its package
void useAndroidAssets(AAssetManager* assets);
sk_sp<SkData> androidAsset(std::string_view name);
void painterUseAndroidFonts(peach_core* core);
uint64_t painterAndroidTextRevision(peach_core* core, peach_node node);
bool painterApplyDrawnTextFade(peach_core* core, peach_node node,
    std::span<const peach_text::WordFadeSpan> fades);
}
