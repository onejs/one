#pragma once

#include "../../native/core/peach_core.h"
#include "../../native/layout/inline_layout.h"
#include "../../native/paint/inline_text_paint.h"
#include "../core/css.h"
#include "include/core/SkColor.h"
#include "include/core/SkRect.h"
#include "include/core/SkFontMgr.h"
#if defined(SK_BUILD_FOR_IOS) || defined(SK_BUILD_FOR_MAC)
#include <CoreText/CoreText.h>
#endif

namespace peach_core_impl {
struct TextFace;
using InlineDecorationStroke = peach_inline::DecorationStroke;
struct InlineTextInk {
  const TextFace* face = nullptr;
  uint64_t revision = 0;
  bool decorated = false;
};
void painterUseCoreText(peach_core* core);
// the fonts the app brings, by the family names its css uses
sk_sp<SkFontMgr> painterAppFonts(peach_core* core);
// the CoreText font manager copies every family name from fontd, about 50 ms; a host starts it at launch
void painterPrepareCoreText();
// the host draws inline text from painterInlineGlyphs rather than recorded pictures
void painterHostDrawsInlineGlyphs(peach_core* core);
#if defined(__linux__) && !defined(__ANDROID__)
void painterUseLinuxFonts(peach_core* core, sk_sp<SkFontMgr> manager, const char* system);
#endif
#if defined(SK_BUILD_FOR_IOS) || defined(SK_BUILD_FOR_MAC)
void painterCoreTextFontRegistered(peach_core* core, CTFontRef face, const char* name);
#endif
const std::vector<peach_inline::Glyphs>* painterInlineGlyphs(
    peach_core* core, peach_node node, InlineTextInk& ink,
    std::vector<InlineDecorationStroke>& decorations, CssSelectionPaint& selection,
    std::vector<SkRect>& selectionRects, bool nativeSelection = false);
const float* painterInlineTint(peach_core* core, peach_node node, uint64_t inkRevision);
}
