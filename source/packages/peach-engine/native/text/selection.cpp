#include "attributed_paragraph.h"
#include "modules/skparagraph/include/Paragraph.h"
#include "grapheme_boundaries.h"
#include "selection_geometry.h"
#include "../paint/paint_facts.h"
#include "../paint/text_input_paint.h"
#include "../core/style/layout_style.h"
#include "../core/style/text_style.h"
#include "../core/style/style_store.h"
#include "../core/utf.h"
#include "../scene_table.h"
#ifdef PEACH_GUEST
#include "paragraph_build.h"
#include "paragraph_style.h"
#include "../core/node_record_columns.h"
#include "../pointer_lane.h"
#endif
#include <emscripten/emscripten.h>
#include <unicode/ubrk.h>
#include <unicode/uchar.h>
#include <unicode/utf16.h>
#include <algorithm>
#include <cmath>
#include <limits>
#include <memory>
#include <optional>

extern "C" uintptr_t peach_scene_slots_lanes(int);
extern "C" const double* peach_paint_selection_record(uint64_t node);
extern "C" int peach_scene_node_valid(uint64_t node);
extern "C" double peach_scene_text(uint64_t node, int operation, double* data);
extern "C" void peach_text_style_read(int slot, int dark);
#if !defined(PEACH_GUEST) && !defined(PEACH_STANDALONE_CORE)
bool peach_text_input::prepareSelectionGeometry(uint64_t node) {
  if (prepareSelectionParagraph(node)) {
    const auto* record = peach_paint_selection_record(node);
    return record && record[0];
  }
  if (peach_scene_node_valid(node)) {
    double empty[3] = {};
    peach_scene_text(node, 4, empty);
  }
  return false;
}
#endif
namespace {
namespace para = skia::textlayout;
struct Rect {
  double x, y, width, height;
  bool rtl = false;
  double leading() const { return rtl ? x + width : x; }
  double trailing() const { return rtl ? x : x + width; }
};
struct Range { int slot, start, end, depth; };
std::u16string text;
std::vector<double> options(30), output;
int status = 0;
const int32_t* integers() { return reinterpret_cast<const int32_t*>(peach_scene_slots_lanes(1)); }
int lane(int slot, int field) {
  const auto* ints = integers();
  return (!ints || slot < 0) ? -1 : ints[slot * peach_scene::kI32Stride + field];
}
void appendText(int slot) {
  if (slot < 0) return;
  text += peach::utf16(peach_scene::text(slot));
}
void collect(int slot, int depth, std::vector<Range>* ranges) {
  if (slot < 0 || depth > 128) return;
  int steps = 0;
  for (int child = lane(slot, peach_scene::kFirstChild); child >= 0 && steps < 4096;
       child = lane(child, peach_scene::kNextSibling), ++steps) {
    const int role = lane(child, peach_scene::kTextRole);
    if (role == peach_scene::kTextFragment) appendText(child);
    else if (role == peach_scene::kTextSpan) {
      const int start = text.size();
      collect(child, depth + 1, ranges);
      if (ranges && text.size() > start) ranges->push_back({child, start, static_cast<int>(text.size()), depth + 1});
    } else if (role == peach_scene::kTextAttachment) text.push_back(0xfffc);
  }
  appendText(slot);
}
std::pair<int, int> grapheme(int index) {
  const auto boundaries = peach_text::graphemeBoundaries(text, status);
  if (boundaries.size() < 2) return {0, 0};
  index = std::clamp(index, 0, static_cast<int>(text.size()));
  auto end = std::upper_bound(boundaries.begin(), boundaries.end(), index);
  if (end == boundaries.end()) end = std::prev(boundaries.end());
  return {*std::prev(end), *end};
}
const double* prepare(uint64_t node) {
#ifdef PEACH_GUEST
  if (!peach_scene_node_valid(node)) { status = 2; output = {0}; return nullptr; }
#endif
  const double* record = peach_paint_selection_record(node);
  const int slot = static_cast<uint32_t>(node);
#ifdef PEACH_GUEST
  if (!peach_core_scene::sceneReplaysText(slot) && peach_text::fontCollection()) {
    auto inputs = peach_text::paragraphInputs(slot, peach_text::textPlatform().scale);
    const double width = std::max(0.0, inputs.width - inputs.pad.left - inputs.pad.right);
    if (const auto* paragraph = peach_text::ensureParagraph(slot, width, inputs)) {
      const bool rich = bool(paragraph->attributed);
      const double selection[] = {
          rich ? peach::pointerLane(paragraph->attributed.get())
               : peach::pointerLane(paragraph->paragraph.get()),
          double(rich), width,
      };
      static double nativeRecord[peach_text_input::kSelectionRecordSize];
      peach_text_input::prepareSelection(slot, selection, nativeRecord);
      record = nativeRecord;
    }
  }
#endif
  if (!record || slot < 0) { status = 2; output = {0}; return nullptr; }
  const int parent = lane(slot, peach_scene::kParent);
  const auto* d = reinterpret_cast<const double*>(peach_scene_slots_lanes(2));
  if (!d) { status = 2; output = {0}; return nullptr; }
  const auto value = [d](int at, int field) { return at < 0 ? 0.0 : d[at * peach_scene::kF64Stride + field]; };
  const auto& facts = peach_paint::nodeFacts(slot);
  const int fieldOwner = peach_text_input::textFieldOwner(slot);
  const bool inlineField = fieldOwner == slot;
  peach_text_style_read(slot, 0);
  const double* t = peach_style_store::outputBuffer();
  peach_text::SelectionStyle style;
  style.height = value(slot, peach_scene::kHeight);
  style.parentWidth = inlineField ? record[10] : value(parent, peach_scene::kWidth);
  style.x = inlineField ? 0 : value(slot, peach_scene::kX);
  style.textStyle(t);
  style.input = fieldOwner >= 0;
  // the record spans a single-line field without marking it a text view
  style.field = record[33] > 0 && !record[34];
  style.placeholder = facts.flags & peach_paint::kNodePlaceholder;
  style.readonly = record[12];
  style.hidden = facts.flags & peach_paint::kNodeSelectionHidden;
  const auto prepared = peach_text::selectionOptions(record, style);
  options.assign(prepared.begin(), prepared.end());
  text.clear(); collect(slot, 0, nullptr);
  return record;
}

struct Paragraph {
  uintptr_t pointer;
  bool attributed;
  peach_text::AttributedParagraph* record() const { return reinterpret_cast<peach_text::AttributedParagraph*>(pointer); }
  para::Paragraph* ordinary() const { return reinterpret_cast<para::Paragraph*>(pointer); }
  std::vector<para::LineMetrics> lines() const {
    if (!pointer) return {};
    if (attributed) return record()->lines();
    std::vector<para::LineMetrics> result;
    ordinary()->getLineMetrics(result);
    return result;
  }
  std::optional<para::LineMetrics> lineAt(int pos) const {
    if (attributed) {
      for (const auto& line : record()->lines())
        if (line.fStartIndex <= size_t(pos) && size_t(pos) < line.fEndIncludingNewline) return line;
      return {};
    }
    para::LineMetrics line;
    if (!ordinary()->getLineMetricsAt(ordinary()->getLineNumberAtUTF16Offset(pos), &line)) return {};
    return line;
  }
  // a text view highlights each line a selection goes on from to the edge its paragraph ends at (RAN, iOS 27.0)
  void fillLines(std::vector<Rect>& rects, int start, int end) const {
    const double width = options[14];
    if (!(width > 0) || !std::isfinite(width)) return;
    const auto all = lines();
    for (size_t i = 0; i + 1 < all.size() && size_t(end) > all[i + 1].fStartIndex; ++i) {
      const auto& line = all[i];
      if (line.fEndIncludingNewline <= size_t(start)) continue;
      double y = std::round((line.fBaseline - line.fAscent) * options[11]) / options[11] - options[15];
      const bool rtl = line.fDirection == para::TextDirection::kRtl;
      double edge = rtl ? width : 0;
      // its letters round to their own top, and one line keeps one top
      const double middle = line.fHeight / 2;
      for (const auto& rect : rects) {
        if (std::abs(rect.y - y) >= middle) continue;
        edge = rtl ? std::min(edge, rect.x) : std::max(edge, rect.x + rect.width);
        y = rect.y;
      }
      const double left = rtl ? 0 : edge, right = rtl ? edge : width;
      if (right > left) rects.push_back({left, y, right - left, options[6], rtl});
    }
    std::stable_sort(rects.begin(), rects.end(), [](const Rect& a, const Rect& b) { return a.y < b.y; });
  }
  std::vector<Rect> rects(int start, int end, bool fills = false) const {
    if (!pointer) return {};
    start = std::max(0, start);
    end = std::max(start, end);
    std::vector<Rect> result;
    const auto metrics = options[0] ? lines() : std::vector<para::LineMetrics>{};
    size_t index = 0;
    auto append = [&](double left, double top, double right, double bottom, para::TextDirection direction) {
      const double clamped = options[15] > 0
          ? std::round(top * options[11]) / options[11] - options[15] : std::max(0.0, top);
      while (index + 1 < metrics.size() && top >= metrics[index + 1].fBaseline - metrics[index + 1].fAscent) ++index;
      result.push_back({left,
          options[0] ? index * options[1] + (index > 0 ? options[2] : 0) : clamped,
          right - left,
          options[6] > 0 ? options[6]
          : options[0] ? options[1] + (index == 0 ? options[2] : 0) + (index + 1 == metrics.size() ? options[3] : 0) : bottom - clamped,
          direction == para::TextDirection::kRtl});
    };
    const auto heightStyle = options[15] > 0 ? para::RectHeightStyle::kMax : para::RectHeightStyle::kTight;
    if (attributed) {
      for (const auto& r : record()->rects(start, end, heightStyle, para::RectWidthStyle::kTight))
        append(static_cast<float>(r.left), static_cast<float>(r.top), static_cast<float>(r.right), static_cast<float>(r.bottom), r.direction);
    } else {
      for (const auto& r : ordinary()->getRectsForRange(start, end, heightStyle, para::RectWidthStyle::kTight))
        append(r.rect.left(), r.rect.top(), r.rect.right(), r.rect.bottom(), r.direction);
    }
    if (fills && options[15] > 0) fillLines(result, start, end);
    // a text view's spans are taller than its lines, so each line starts where the last one ended.
    if (options[15] > 0 && result.size() > 1) {
      double lineY = result.front().y;
      double prevBottom = -INFINITY;
      double lineBottom = result.front().y + result.front().height;
      for (size_t i = 1; i < result.size(); ++i) {
        const double rawY = result[i].y;
        if (rawY > lineY) {
          prevBottom = lineBottom;
          lineY = rawY;
          lineBottom = -INFINITY;
        }
        const double covered = prevBottom - rawY;
        if (covered > 0) {
          result[i].y += covered;
          result[i].height = std::max(0.0, result[i].height - covered);
        }
        lineBottom = std::max(lineBottom, result[i].y + result[i].height);
      }
    }
    // filled lines touch, so an edge between two pixels would show as a seam
    if (fills && options[15] > 0)
      for (auto& rect : result) {
        const double bottom = std::round((rect.y + rect.height) * options[11]) / options[11];
        rect.y = std::round(rect.y * options[11]) / options[11];
        rect.height = bottom - rect.y;
      }
    return result;
  }
  std::vector<Rect> graphemeRects(int index, bool previous) const {
    const int clamped = std::clamp(index, 0, static_cast<int>(text.size()));
    const auto [start, end] = grapheme(previous && clamped > 0 ? clamped - 1 : clamped);
    return rects(start, end);
  }
};
void rectOutput(const std::vector<Rect>& rects) {
  output = {static_cast<double>(rects.size())};
  for (const auto& r : rects) output.insert(output.end(), {r.x, r.y, r.width, r.height});
}
void handles(const Paragraph& paragraph, int start, int end) {
  const bool readonly = options[16], ios = options[17];
  const double radius = readonly ? 8 : ios ? 8.25 : 5;
  output = {0, 0, 0, 0, 0, 0, radius};
  if (options[18] || start < 0 || end < 0 || start == end) return;
  const double offset = ios ? radius - 3 : 5;
  // a UITextField's knobs overlap the ends of its highlight, with no further offset.
  const bool span = options[6] > 0;
  const auto first = paragraph.graphemeRects(std::min(start, end), false);
  const auto last = paragraph.graphemeRects(std::max(start, end), true);
  if (!first.empty()) {
    const auto& r = first.front();
    output[0] = 1; output[1] = r.leading() + (ios ? 1 : 0);
    output[2] = readonly || ios ? r.y - offset + (ios && !span ? -2.0 / 3 : 0) : r.y + r.height + offset;
  }
  if (!last.empty()) {
    const auto& r = last.back();
    output[3] = 1; output[4] = r.trailing();
    // a selection that starts in right-to-left text ends at the left of its last line (RAN, iOS 27.0)
    const int from = std::min(start, end), to = std::max(start, end);
    const auto begins = ios ? paragraph.lineAt(from) : std::nullopt;
    if (begins && begins->fDirection == para::TextDirection::kRtl) {
      const auto ends = paragraph.lineAt(to - 1);
      for (const auto& rect : paragraph.rects(ends ? std::max(from, static_cast<int>(ends->fStartIndex)) : from, to))
        output[4] = std::min(output[4], rect.x);
    }
    output[5] = r.y + r.height + offset + (ios && !span ? 4.0 / 3 : 0);
  }
}
int hitHandle(double x, double y) {
  if (output.size() < 6 || !std::isfinite(x) || !std::isfinite(y)) return 0;
  auto distance = [&](int at, double up) {
    if (!output[at]) return -1.0;
    const double dx = x - output[at + 1], dy = y - output[at + 2];
    return std::abs(dx) <= options[20] && dy >= -up && dy <= options[23] ? dx * dx + dy * dy : -1.0;
  };
  if (options[19]) {
    const double start = distance(0, options[21]), end = distance(3, options[22]);
    if (start < 0 && end < 0) return 0;
    return end < 0 || (start >= 0 && start <= end) ? 1 : 2;
  }
  for (int at : {0, 3}) if (output[at]) {
    const double dx = x - output[at + 1], dy = y - output[at + 2];
    if (std::sqrt(dx * dx + dy * dy) < 12) return at == 0 ? 1 : 2;
  }
  return 0;
}
// a caret keeps to the letter beside it that reads the paragraph's way, and starts a line at the edge the
// paragraph starts from (RAN, iOS 27.0)
double caretX(const Paragraph& paragraph, int pos, const Rect& beside) {
  if (pos >= static_cast<int>(text.size())) return beside.trailing();
  const auto line = paragraph.lineAt(pos);
  if (!line) return beside.leading();
  const bool rtl = line->fDirection == para::TextDirection::kRtl;
  if (beside.rtl == rtl) return beside.leading();
  if (static_cast<size_t>(pos) == line->fStartIndex) return line->fLeft + (rtl ? line->fWidth : 0);
  const auto before = paragraph.graphemeRects(pos, true);
  return !before.empty() && before.back().rtl == rtl ? before.back().trailing() : beside.leading();
}
// where the letters of a line read both ways, a tap goes to the nearest caret
std::optional<int> nearestCaret(const Paragraph& paragraph, int pos, double x) {
  const auto line = paragraph.lineAt(pos);
  if (!line) return {};
  const int start = static_cast<int>(line->fStartIndex);
  const int end = std::min(static_cast<int>(line->fEndIndex), static_cast<int>(text.size()));
  const auto rects = paragraph.rects(start, end);
  const bool rtl = line->fDirection == para::TextDirection::kRtl;
  if (std::none_of(rects.begin(), rects.end(), [&](const Rect& rect) { return rect.rtl != rtl; })) return {};
  int nearest = pos;
  double distance = INFINITY;
  for (int at = start; at <= end;) {
    const auto beside = paragraph.graphemeRects(at, at == end);
    if (!beside.empty()) {
      const double caret = at == end ? beside.back().trailing() : caretX(paragraph, at, beside.front());
      if (std::abs(caret - x) < distance) { distance = std::abs(caret - x); nearest = at; }
    }
    if (at == end) break;
    at = std::max(at + 1, grapheme(at).second);
  }
  return nearest;
}
void caret(const Paragraph& paragraph, int pos, bool nativeTextView) {
  const int length = static_cast<int>(text.size());
  pos = std::clamp(pos, 0, length);
  double x, top = 0, height;
  double emptyX = 0;
  if (paragraph.pointer && paragraph.attributed) {
    const auto lines = paragraph.lines();
    if (!lines.empty()) emptyX = lines.front().fLeft;
  } else if (options[24] && (text.empty() || options[9])) {
    const double width = options[25] - options[26] - options[27];
    const double offset = peach_text::singleLineClipOffset(options[12], options[13], width, 0);
    if (offset > 0) emptyX = options[26] + offset - options[28];
  }
  if (text.empty()) { x = emptyX; height = options[4] > 0 ? options[4] : options[5] * 1.2; }
  else {
    if (!paragraph.pointer) { output = {0}; return; }
    const auto rects = paragraph.graphemeRects(pos, pos == length);
    if (rects.empty()) { output = {0}; return; }
    const auto& r = pos < length ? rects.front() : rects.back();
    x = caretX(paragraph, pos, r); top = r.y; height = r.height;
    if (pos == length && pos > 0 && text[pos - 1] == u'\n') {
      const size_t at = static_cast<size_t>(pos);
      const auto lines = paragraph.lines();
      const para::LineMetrics* trailing = nullptr;
      const para::LineMetrics* hard = nullptr;
      for (const auto& line : lines) {
        if (!trailing && line.fStartIndex == at && line.fEndIndex == at) trailing = &line;
      }
      if (!trailing) for (const auto& line : lines)
        if (line.fEndIncludingNewline == at && line.fStartIndex == at) { trailing = &line; break; }
      for (const auto& line : lines)
        if (line.fEndIncludingNewline == at && line.fStartIndex <= at - 1 && at - 1 <= line.fEndIncludingNewline) { hard = &line; break; }
      if (!hard) for (const auto& line : lines)
        if (line.fStartIndex <= at - 1 && at - 1 <= line.fEndIndex) { hard = &line; break; }
      const auto* line = trailing ? trailing : hard;
      const double lineHeight = line && line->fHeight > 0 ? line->fHeight : r.height;
      const double lineTop = line && std::isfinite(line->fAscent) && std::isfinite(line->fBaseline)
          ? line->fBaseline + (line->fAscent < 0 ? line->fAscent : -line->fAscent) : r.y;
      double width = paragraph.attributed ? paragraph.record()->width() : paragraph.ordinary()->getMaxWidth();
      if (!std::isfinite(width)) width = options[14];
      x = trailing && line && std::isfinite(line->fLeft) ? std::max(0.0, line->fLeft)
          : peach_text::singleLineClipOffset(options[12], options[13], width, 0);
      top = trailing ? lineTop : lineTop + lineHeight;
      height = lineHeight;
    }
  }
  if (options[9]) x = emptyX;
  const bool empty = text.empty() || options[9];
  if ((options[8] ? !empty : empty) && options[7] && std::isfinite(options[10]) &&
      options[11] > 0 && std::isfinite(options[11])) {
    top = -1;
    height = std::ceil((options[10] + 5.0 / 3) * options[11] - 1e-6) / options[11];
  }
  if (paragraph.pointer && paragraph.attributed && !options[8] && options[7]) {
    if (const auto c = paragraph.record()->caret(static_cast<uint32_t>(pos), options[11], options[12], options[13])) {
      top = c->top; height = c->height; if (c->x) x = *c->x;
    }
  }
  if (nativeTextView && !empty && !paragraph.attributed && paragraph.pointer) {
    auto* shaped = paragraph.ordinary();
    const size_t offset = std::min<size_t>(static_cast<size_t>(pos), text.size() - 1);
    const bool extraLine = pos == length && text.back() == u'\n';
    para::LineMetrics line;
    if (shaped->getLineMetricsAt(shaped->getLineNumberAtUTF16Offset(offset), &line)) {
      const double lineTop = line.fBaseline - line.fAscent + (extraLine ? line.fHeight : 0);
      const auto scale = options[11];
      if (scale > 0 && std::isfinite(scale)) {
        top = std::round(lineTop * scale) / scale - 1;
        height = peach_text::textViewCaretHeight(line.fHeight, scale);
      }
    }
  }
  // the caret is centered in text space but clipped at the text view's edge.
  const double minX = options[17] && !options[8] ? 1.0 - options[28] : 1.0;
  output = {1, std::max(minX, x), top, height};
}
struct Segment { int start, end; bool word; };
// the word, emoji or single character that starts at or runs over index
Segment segment(int index) {
  UErrorCode error = U_ZERO_ERROR;
  const std::unique_ptr<UBreakIterator, decltype(&ubrk_close)> words(
      ubrk_open(UBRK_WORD, nullptr, reinterpret_cast<const UChar*>(text.data()), text.size(), &error), ubrk_close);
  if (U_FAILURE(error)) { status = -1; return {}; }
  int end = ubrk_following(words.get(), index);
  const int kind = ubrk_getRuleStatus(words.get());
  int start = ubrk_previous(words.get());
  if (kind >= UBRK_WORD_NUMBER) {
    // UIKit splits dotted words but keeps decimal numbers together.
    if (kind == UBRK_WORD_LETTER) {
      if (text[index] == u'.') return {index, index + 1, false};
      for (int at = index; at > start; --at) if (text[at - 1] == u'.') { start = at; break; }
      for (int at = index; at < end; ++at) if (text[at] == u'.') { end = at; break; }
    }
    return {start, end, true};
  }
  const auto [first, last] = grapheme(index);
  UChar32 character;
  U16_GET(text.data(), 0, first, static_cast<int>(text.size()), character);
  return {first, last, u_hasBinaryProperty(character, UCHAR_EXTENDED_PICTOGRAPHIC) ||
                           u_hasBinaryProperty(character, UCHAR_EMOJI_PRESENTATION)};
}
}
extern "C" {
EMSCRIPTEN_KEEPALIVE char16_t* peach_selection_text_buffer(int size) { text.resize(static_cast<size_t>(std::max(0, size))); return text.data(); }
EMSCRIPTEN_KEEPALIVE const char16_t* peach_selection_collect(int slot) { text.clear(); collect(slot, 0, nullptr); return text.data(); }
EMSCRIPTEN_KEEPALIVE int peach_selection_text_length() { return text.size(); }
EMSCRIPTEN_KEEPALIVE int peach_selection_status() { return status; }
EMSCRIPTEN_KEEPALIVE int peach_selection_host(int slot) {
  int host = -1;
  for (int steps = 0; slot >= 0 && steps < 4096; ++steps) {
    const int role = lane(slot, peach_scene::kTextRole);
    if (role == peach_scene::kTextSpan) {
      host = slot;
      slot = lane(slot, peach_scene::kParent);
      continue;
    }
    if (role != peach_scene::kTextFragment &&
        (lane(slot, peach_scene::kFlags) & peach_scene::kTextNode)) {
      host = slot;
    }
    break;
  }
  return host;
}
EMSCRIPTEN_KEEPALIVE const double* peach_selection_word(int index) {
  status = peach_text_require_utf16(text.data(), text.size());
  output = {0, 0};
  if (text.empty() || status) return output.data();
  const auto found = segment(std::clamp(index, 0, static_cast<int>(text.size()) - 1));
  output = {static_cast<double>(found.start), static_cast<double>(found.end)};
  return output.data();
}
// what the edit menu's Select takes at a caret: the word it touches, else back to the start of
// the word before it, else on to the first word (RAN, iOS 27.2)
const double* peach_selection_word_touching(int caret) {
  status = peach_text_require_utf16(text.data(), text.size());
  const int size = text.size();
  caret = std::clamp(caret, 0, size);
  output = {static_cast<double>(caret), static_cast<double>(caret)};
  if (status) return output.data();
  for (int at = caret; at >= 0 && at >= caret - 1; --at) {
    if (at == size) continue;
    const auto found = segment(at);
    if (!found.word) continue;
    output = {static_cast<double>(found.start), static_cast<double>(found.end)};
    return output.data();
  }
  for (int at = caret; at > 0;) {
    const auto found = segment(at - 1);
    if (found.word) { output[0] = found.start; return output.data(); }
    if (found.start >= at) break;
    at = found.start;
  }
  for (int at = caret; at < size;) {
    const auto found = segment(at);
    if (found.word) { output[1] = found.start; return output.data(); }
    if (found.end <= at) break;
    at = found.end;
  }
  return output.data();
}
// the caret a word granularity placement at index, inside the text, snaps to:
// UIKit's pleasing boundary takes the word start within one utf-16 unit of it,
// else the word end
EMSCRIPTEN_KEEPALIVE double peach_selection_word_caret(int index) {
  const double* bounds = peach_selection_word(index);
  return index - bounds[0] <= 1 ? bounds[0] : bounds[1];
}
EMSCRIPTEN_KEEPALIVE const double* peach_selection_query(uint64_t node,
    int operation, int start, int end, double x, double y) {
  status = 0;
#if !defined(PEACH_GUEST) && !defined(PEACH_STANDALONE_CORE)
  if (operation == 9) {
    output = {double(peach_text_input::prepareSelectionGeometry(node))};
    return output.data();
  }
#endif
  const double* record = prepare(node);
  if (!record) return output.data();
  const Paragraph paragraph{static_cast<uintptr_t>(record[0]), record[1] != 0};
  if (operation == 0) rectOutput(paragraph.rects(std::min(start, end), std::max(start, end), x != 0));
  else if (operation == 1 || operation == 2) rectOutput(paragraph.graphemeRects(start, operation == 2));
  else if (operation == 3) {
    if (!paragraph.pointer || !std::isfinite(x) || !std::isfinite(y)) { output = {0}; return output.data(); }
    const int pos = paragraph.attributed ? paragraph.record()->position(x, y).position : paragraph.ordinary()->getGlyphPositionAtCoordinate(x, y).position;
    if (const auto nearest = text.empty() ? std::nullopt : nearestCaret(paragraph, std::min<int>(pos, text.size() - 1), x)) {
      output = {static_cast<double>(*nearest)};
      return output.data();
    }
    const auto [first, last] = grapheme(pos);
    const auto rects = paragraph.rects(first, last);
    output = {static_cast<double>(pos <= first || pos >= last ? pos : rects.empty() || (x < rects.front().x + rects.front().width / 2) != rects.front().rtl ? first : last)};
  } else if (operation == 4 || operation == 5) {
    const auto& facts = peach_paint::nodeFacts(static_cast<uint32_t>(node));
    const auto clampIndex = [](double value) {
      return std::isfinite(value)
          ? static_cast<int>(std::clamp(value, -1.0, static_cast<double>(std::numeric_limits<int>::max())))
          : -1;
    };
    start = clampIndex(facts.selectionStart);
    end = clampIndex(facts.selectionEnd);
    handles(paragraph, start, end);
    if (operation == 5) output = {static_cast<double>(hitHandle(x, y))};
  } else if (operation == 6) {
    const int field = peach_text_input::textFieldOwner(static_cast<uint32_t>(node));
    caret(paragraph, start, options[7] && field >= 0 &&
        peach_style_store::layoutStyleFlag(field, peach_style_store::field("_textKitLeadingAbove")));
  }
  else if (operation == 8) output = {options[16] ? 8.0 : options[17] ? 8.25 : 5.0};
  else if (operation == 7) {
    output = {0};
    for (const auto& line : paragraph.lines()) {
      const size_t first = std::min(text.size(), line.fStartIndex);
      const size_t last = std::min(text.size(), line.fEndExcludingWhitespaces);
      if (first >= last) continue;
      output[0] += 1;
      output.insert(output.end(), {static_cast<double>(first), static_cast<double>(last),
          x + line.fLeft, y + line.fBaseline - line.fAscent, line.fWidth, line.fHeight});
    }
  }
  return output.data();
}
EMSCRIPTEN_KEEPALIVE const double* peach_selection_inline(uint64_t node, uint64_t targetNode,
    int mode, double x, double y) {
  status = 0;
  const double* record = prepare(node);
  if (!record || !peach_scene_node_valid(targetNode)) { output = {mode == 1 ? -1.0 : 0.0}; return output.data(); }
  const int slot = static_cast<uint32_t>(node), target = static_cast<uint32_t>(targetNode);
  text.clear(); std::vector<Range> ranges; collect(slot, 0, &ranges);
  const Paragraph paragraph{static_cast<uintptr_t>(record[0]), record[1] != 0};
  output = {0};
  if (mode == 0) {
    if (slot == target && !text.empty()) output = {1, 0, static_cast<double>(text.size())};
    else for (const auto& range : ranges) if (range.slot == target) {
      output = {1, static_cast<double>(range.start), static_cast<double>(range.end)}; break;
    }
  } else if (mode == 1) {
    output = {-1};
    const Range* best = nullptr;
    for (const auto& range : ranges) {
      if (best && (range.depth < best->depth ||
          (range.depth == best->depth && (range.end - range.start > best->end - best->start ||
          (range.end - range.start == best->end - best->start &&
          lane(range.slot, peach_scene::kTag) < lane(best->slot, peach_scene::kTag)))))) continue;
      for (const auto& r : paragraph.rects(range.start, range.end))
        if (x >= r.x && x <= r.x + r.width && y >= r.y && y <= r.y + r.height) {
          best = &range;
          break;
        }
      }
    if (best) output = {static_cast<double>(best->slot)};
  } else {
    for (const auto& range : ranges) if (range.slot == target) {
      double left = INFINITY, top = INFINITY, right = -INFINITY, bottom = -INFINITY;
      for (const auto& r : paragraph.rects(range.start, range.end)) {
        left = std::min(left, r.x); top = std::min(top, r.y);
        right = std::max(right, r.x + r.width); bottom = std::max(bottom, r.y + r.height);
      }
      if (std::isfinite(left) && std::isfinite(top)) output = {1, left, top, std::max(0.0, right - left), std::max(0.0, bottom - top)};
      break;
    }
  }
  return output.data();
}
}
