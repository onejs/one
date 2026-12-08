#pragma once

// the text extension's state: string atoms, interned font descriptors and
// each root Text's flattened record (peach_core_text.h)
#include "../core/core.h"
#include "../../native/core/peach_core_text.h"
#include "../../native/layout/layout.h"

#include <string_view>

namespace peach_text { struct WordFadeSpan; }

namespace peach_core_impl {
struct TextModel;
TextModel* textModelCreate();
void textModelDestroy(TextModel* model);
bool atomValid(peach_core* core, uint32_t atom);
// interns a style text entry's string (fontFamily, fontVariationSettings)
uint32_t textAtom(peach_core* core, std::string_view text);
std::string_view atomString(peach_core* core, uint32_t atom);
// a text node whose parent is a text node: it has no layout and adds runs to its root
bool textSpan(peach_core* core, int slot);
void textLayoutBegin(peach_core* core);
bool prepareDetachedTextSlice(peach_core* core);
void textPrepare(peach_core* core, int slot);
void textAttachmentLayoutChanged(peach_core* core, int slot);
bool textHasAttachments(peach_core* core);
void textPlaceAttachments(peach_core* core, std::vector<peach_layout::NativeFrame>& frames, size_t firstFrame);
// the closest ancestor with a mounted box, across any nested Text spans
int textMountParent(peach_core* core, int slot);
const peach_text_record* textRecord(peach_core* core, int slot);
peach_status textSelectionSet(peach_core*, peach_surface, peach_text_point anchor, peach_text_point focus);
void textSelectionRefresh(peach_core* core);
bool textSelectionCopy(peach_core* core);
TextPointer textSelectionPointer(peach_core*, peach_pointer_phase, const peach_pointer_point&, int hit, double time);
void textSelectionFrame(peach_core* core, double time);
double textSelectionNextFrame(peach_core* core);
bool textSelectionKey(peach_core* core, const peach_key_event&);
std::span<const std::pair<size_t, size_t>> textSelectedRanges(peach_core* core, int slot);
// copies the root's settled padding plus border into its record after layout
void textInsetsSettle(peach_core* core, int slot);
// raises PEACH_EVENT_TEXT_FAILED for each root Text the host shaper failed this layout
void textFailuresReport(peach_core* core);
const peach_font_descriptor* fontDescriptor(peach_core* core, peach_font font);
void textRecordRetire(peach_core* core, int slot);
// hands the host a node's font as soon as css styles it, so the host can load it before layout measures
void textPrepareFace(peach_core* core, int slot);
void textParagraphApply(peach_core* core, int slot, const uint8_t* bytes, size_t len);
struct TextIntrinsicMeasurement {
  peach_text_layout metrics{};
  bool singleLine = false;
};
struct TextIntrinsicShaper {
  TextIntrinsicMeasurement (*measure)(void*, const peach_text_record*, double maximum) = nullptr;
};
peach_status textSetShaper(peach_core* core, const peach_text_shaper* shaper,
    void (*retireParagraph)(void* user, peach_node node),
    void (*prepareDetachedParagraph)(void* user, const peach_text_record*) = nullptr,
    bool clampsWidth = false,
    void (*prepareFonts)(void* user, const peach_font* fonts, size_t count) = nullptr,
    TextIntrinsicShaper intrinsic = {});
void textSeedMeasurement(peach_core*, const peach_text_record&, double maximum, const TextIntrinsicMeasurement&);
void textClearMeasurements(peach_core*);
// the host's shaper, or null when the painter shapes
const peach_text_shaper* textShaper(peach_core* core);
void textSetFadeMotionQuery(peach_core* core, bool (*reduceMotion)(void* user));
void textQueueFade(peach_core* core, peach_node node, size_t start);
bool textHasFades(peach_core* core);
bool textFadeActive(peach_core* core, peach_node node);
void textVisitFades(peach_core* core, peach_surface surface, void* user,
    void (*apply)(void* user, peach_node node, std::span<const peach_text::WordFadeSpan>));
// a root Text's size and guides (width, height, first and last baseline) from
// the host shaper at Yoga's content box and modes; PEACH_E_STATE for a slot
// that is no shaped root Text
peach_status textMeasure(peach_core* core, int slot, double width, int widthMode, double height, int heightMode,
    double* out);
}  // namespace peach_core_impl
