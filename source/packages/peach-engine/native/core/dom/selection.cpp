#include "selection.h"
#include "../utf.h"
#include "../../layout/block_layout.h"
#include "../../layout/layout.h"
#include "../../scene_table.h"
#include "../style/peach_core_closure_fields.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#ifndef PEACH_NO_INLINE_LAYOUT
#include "../../text/grapheme_boundaries.h"
#include <unicode/ubrk.h>
#endif
#include <utility>

using namespace peach_core_impl;
using namespace peach_scene;

namespace {
int textParent(SelectionHost& host, int slot) {
  return host.parent(slot);
}

int paragraphRoot(SelectionHost& host, int slot) {
  size_t steps = 0;
  while (slot >= 0 && host.textSpan(slot) && steps < 4096) {
    slot = textParent(host, slot);
    ++steps;
  }
  return slot;
}

int selectionSlot(SelectionHost& host, peach_text_point point) {
  const int slot = host.resolve(point.node);
  if (slot < 0 || !host.live(slot)) return -1;
  for (int at = slot; at >= 0; at = textParent(host, at))
    if (at == host.container()) return slot;
  return -1;
}

std::vector<int> pathToRoot(SelectionHost& host, int slot) {
  std::vector<int> path;
  for (; slot >= 0; slot = textParent(host, slot)) path.push_back(slot);
  return path;
}

bool before(SelectionHost& host, int left, size_t leftOffset, int right, size_t rightOffset) {
  if (left == right) return leftOffset < rightOffset;
  auto a = pathToRoot(host, left);
  auto b = pathToRoot(host, right);
  while (!a.empty() && !b.empty() && a.back() == b.back()) {
    a.pop_back();
    b.pop_back();
  }
  if (a.empty()) return leftOffset != SIZE_MAX;
  if (b.empty()) return rightOffset == SIZE_MAX;
  for (int sibling = a.back(); sibling >= 0; sibling = host.nextSibling(sibling))
    if (sibling == b.back()) return true;
  return false;
}

int selectionBlock(SelectionHost& host, int paragraph) {
  if (!peach_layout::inBlockFlow(paragraph)) return paragraph;
  for (int at = textParent(host, paragraph); at >= 0; at = textParent(host, at))
    if (peach_layout::blockLevel(at) || peach_layout::isCssFlexContainer(at)) return at;
  return paragraph;
}

void appendRange(std::vector<std::pair<size_t, size_t>>& ranges, size_t start, size_t end) {
  if (!ranges.empty() && ranges.back().second == start) ranges.back().second = end;
  else ranges.emplace_back(start, end);
}

size_t characterOffset(std::string_view text, size_t offset) {
  if (offset >= text.size()) return text.size();
  while (offset && (static_cast<uint8_t>(text[offset]) & 0xc0) == 0x80) --offset;
  return offset;
}

int nextNode(SelectionHost& host, int slot, int stop = -1) {
  if (const int first = host.firstChild(slot); first >= 0) return first;
  for (int at = slot; at != stop && at >= 0; at = textParent(host, at)) {
    const int next = host.nextSibling(at);
    if (next >= 0) return next;
  }
  return -1;
}

size_t paragraphLength(SelectionHost& host, int slot) {
  if (peach_layout::inBlockFlow(slot)) return host.text(slot).size();
  const auto* record = host.textRecord(slot);
  return record ? record->len : 0;
}

std::vector<peach_rect> rects(SelectionHost& host, int slot, size_t start, size_t end) {
#ifdef PEACH_NO_INLINE_LAYOUT
  return {};
#else
  if (start >= end) return {};
  std::vector<peach_rect> result(8);
  size_t count = 0;
  if (host.rangeRects(slot, start, end, result.data(), result.size(), &count) != PEACH_OK)
    return {};
  if (count > result.size()) {
    result.resize(count);
    if (host.rangeRects(slot, start, end, result.data(), result.size(), &count) != PEACH_OK)
      return {};
  }
  result.resize(count);
  return result;
#endif
}

std::vector<size_t> boundaries(std::string_view source) {
  std::vector<size_t> offsets{0};
#ifndef PEACH_NO_INLINE_LAYOUT
  int status = 0;
  const auto utf16 = peach::utf16(source);
  const auto breaks = peach_text::graphemeBoundaries(utf16, status);
  if (!status && breaks.size() > 1) {
    size_t byte = 0, unit = 0;
    for (size_t index = 1; index < breaks.size(); ++index) {
      while (unit < size_t(breaks[index]) && byte < source.size()) {
        unit += uint8_t(source[byte]) >= 0xf0 ? 2 : 1;
        do { ++byte; } while (byte < source.size() && (uint8_t(source[byte]) & 0xc0) == 0x80);
      }
      offsets.push_back(byte);
    }
    return offsets;
  }
#endif
  for (size_t index = 1; index < source.size(); ++index)
    if ((uint8_t(source[index]) & 0xc0) != 0x80) offsets.push_back(index);
  offsets.push_back(source.size());
  return offsets;
}

std::pair<size_t, size_t> word(std::string_view source, size_t byte) {
  const auto offsets = boundaries(source);
  if (source.empty()) return {};
#ifndef PEACH_NO_INLINE_LAYOUT
  const auto units = peach::utf16(source);
  UErrorCode status = U_ZERO_ERROR;
  UBreakIterator* iterator = ubrk_open(UBRK_WORD, nullptr,
      reinterpret_cast<const UChar*>(units.data()), units.size(), &status);
  if (iterator) {
    if (!units.empty()) {
      const auto unit = std::min(peach::utf16(source.substr(0, std::min(byte, source.size()))).size(), units.size() - 1);
      const int end = ubrk_following(iterator, unit);
      const auto kind = ubrk_getRuleStatus(iterator);
      const int start = ubrk_previous(iterator);
      ubrk_close(iterator);
      if (U_SUCCESS(status) && start >= 0 && end >= 0 && kind != UBRK_WORD_NONE)
        return {peach::utf8(std::u16string_view(units).substr(0, start)).size(),
                peach::utf8(std::u16string_view(units).substr(0, end)).size()};
    } else {
      ubrk_close(iterator);
    }
  }
#endif
  if (offsets.size() < 2) return {0, source.size()};
  auto end = std::upper_bound(offsets.begin(), offsets.end(), byte);
  if (end == offsets.end()) --end;
  return {*std::prev(end), *end};
}

peach_text_point fromParagraph(SelectionHost& host, int slot, size_t byte) {
  if (peach_layout::inBlockFlow(slot))
    return textSelectionLevel(host, slot) == 2 ? peach_text_point{host.handle(slot), byte} : peach_text_point{};
  const auto* record = host.textRecord(slot);
  if (!record) return {};
  for (size_t index = 0; index < record->run_count; ++index) {
    const auto& run = record->runs[index];
    if (run.kind != PEACH_TEXT_RUN_TEXT || byte < run.start || byte > run.end) continue;
    const int source = host.resolve(run.node);
    if (source >= 0 && textSelectionLevel(host, source) == 2) return {run.node, byte - run.start};
  }
  return {};
}

size_t toParagraph(SelectionHost& host, int paragraph, peach_text_point point) {
  if (peach_layout::inBlockFlow(paragraph)) return point.offset;
  const auto* record = host.textRecord(paragraph);
  if (record) for (size_t index = 0; index < record->run_count; ++index) {
    const auto& run = record->runs[index];
    if (run.node == point.node && run.kind == PEACH_TEXT_RUN_TEXT)
      return std::min(run.start + point.offset, size_t(run.end));
  }
  return SIZE_MAX;
}

double distance(const peach_rect& box, double x, double y) {
  const double dx = x - std::clamp(x, box.x, box.x + box.width);
  const double dy = y - std::clamp(y, box.y, box.y + box.height);
  return dx * dx + dy * dy;
}

// the grapheme boundary nearest a point beside box, one of a record paragraph's line rects
size_t recordCaret(SelectionHost& host, int root, const peach_text_record& record,
                   const std::vector<size_t>& offsets, const peach_rect& box, double px, double py) {
  const double* insets = record.content_insets;
  const auto* size = host.doubles(root);
  const double cx = std::clamp(px, box.x + 0.001, box.x + std::max(0.001, box.width - 0.001)) - insets[3];
  const double cy = std::clamp(py, box.y + 0.001, box.y + std::max(0.001, box.height - 0.001)) - insets[0];
  const auto hit = host.paragraphHit(root, record, std::max(0.0, size[kWidth] - insets[1] - insets[3]),
      std::max(0.0, size[kHeight] - insets[0] - insets[2]), cx, cy);
  if (hit == SIZE_MAX || offsets.empty()) return SIZE_MAX;
  const auto end = std::upper_bound(offsets.begin(), offsets.end(), hit);
  if (end == offsets.end()) return offsets.back();
  if (end == offsets.begin()) return offsets.front();
  const size_t start = *std::prev(end);
  const auto glyph = rects(host, root, start, *end);
  if (glyph.empty()) return start;
  const bool rtl = record.paragraph.writing_direction == PEACH_ENUM_writingDirection_rtl;
  return (px >= glyph.front().x + glyph.front().width / 2) != rtl ? *end : start;
}

peach_text_point caretAt(SelectionHost& host, int root, double x, double y) {
  if (!host.localPoint(root, x, y)) return {};
  size_t byte = 0;
  if (peach_layout::inBlockFlow(root)) {
    if (!host.inlineCaret(root, x, y, &byte)) return {};
    return fromParagraph(host, root, byte);
  }
  const auto* record = host.textRecord(root);
  if (!record || !record->len) return {};
  const auto boxes = rects(host, root, 0, record->len);
  if (boxes.empty()) return {};
  const auto closest = std::min_element(boxes.begin(), boxes.end(), [&](const auto& a, const auto& b) {
    return distance(a, x, y) < distance(b, x, y);
  });
  const auto& box = *closest;
  const auto offsets = boundaries({record->utf8, record->len});
  const auto nearest = [&](double px, double py) {
    return recordCaret(host, root, *record, offsets, box, px, py);
  };
  byte = nearest(x, y);
  return byte == SIZE_MAX ? peach_text_point{} : fromParagraph(host, root, byte);
}

int columnOf(SelectionHost& host, int slot) {
  const int surface = host.root();
  for (int at = slot, parent = textParent(host, at); parent >= 0 && at != surface;
       at = parent, parent = textParent(host, at)) {
    // inline boxes side by side on a line, like a code line's tokens, are not columns
    if (host.kind(at) == PEACH_NODE_TEXT || peach_layout::inlineLevel(at)) continue;
    const auto box = host.bounds(at);
    for (int sibling = host.firstChild(parent); sibling >= 0;
         sibling = host.nextSibling(sibling)) {
      if (sibling == at || host.kind(sibling) == PEACH_NODE_TEXT || peach_layout::inlineLevel(sibling)) continue;
      const auto other = host.bounds(sibling);
      if (box.width <= 0 || other.width <= 0 || other.height <= 0 || box.height <= 0) continue;
      if ((box.x + box.width <= other.x + 0.01 || other.x + other.width <= box.x + 0.01) &&
          box.y < other.y + other.height && other.y < box.y + box.height)
        return at;
    }
  }
  return surface;
}

int nearestParagraph(SelectionHost& host, int scope, double x, double y) {
  int nearest = -1;
  // the nearest line first, then the nearest text on it, as browsers resolve a point beside text
  std::pair best{INFINITY, INFINITY};
  for (int at = scope; at >= 0; at = nextNode(host, at, scope)) {
    if (host.kind(at) != PEACH_NODE_TEXT || host.textSpan(at) ||
        !paragraphLength(host, at) || textSelectionLevel(host, at) != 2) continue;
    const auto box = host.bounds(at);
    if (box.width <= 0 || box.height <= 0) continue;
    const std::pair delta{std::abs(y - std::clamp(y, box.y, box.y + box.height)),
                          std::abs(x - std::clamp(x, box.x, box.x + box.width))};
    if (delta < best) {
      best = delta;
      nearest = at;
    }
  }
  return nearest;
}

peach_rect caretRect(SelectionHost& host, peach_text_point point, bool trailing) {
  const int source = selectionSlot(host, point);
  if (source < 0 || host.kind(source) != PEACH_NODE_TEXT) return {};
  const int paragraph = paragraphRoot(host, source);
  const size_t byte = toParagraph(host, paragraph, point);
  if (byte == SIZE_MAX) return {};
  const auto* record = host.textRecord(paragraph);
  const std::string_view text = record ? std::string_view(record->utf8, record->len)
                                       : host.text(source);
  const auto offsets = boundaries(text);
  const auto next = std::lower_bound(offsets.begin(), offsets.end(), byte);
  if (next == offsets.end() || offsets.size() < 2) return {};
  const bool previous = next != offsets.begin() && (trailing || next + 1 == offsets.end());
  const auto boxes = previous ? rects(host, paragraph, *std::prev(next), *next)
                              : rects(host, paragraph, *next, *std::next(next));
  if (boxes.empty()) return {};
  auto box = previous ? boxes.back() : boxes.front();
  const bool rtl = record && record->paragraph.writing_direction == PEACH_ENUM_writingDirection_rtl;
  if (previous != rtl) box.x += box.width;
  box.width = 1;
  return host.projectBox(paragraph, box);
}

bool samePoint(peach_text_point a, peach_text_point b) {
  return a.node == b.node && a.offset == b.offset;
}

peach_rect handleRect(SelectionHost& host, peach_text_point point, bool trailing) {
  auto stem = caretRect(host, point, trailing);
  if (stem.height <= 0) return {};
  const int slot = host.resolve(point.node);
  if (slot < 0) return {};
  const double x = stem.x, y = stem.y + stem.height / 2;
  const auto& device = host.device();
  if (x < 0 || x > device.width || y < 0 || y > device.height) return {};
  for (int at = textParent(host, slot); at >= 0; at = textParent(host, at)) {
    if (!(host.integers(at)[kFlags] & kOverflowClip)) continue;
    const auto clip = host.bounds(at);
    if (x < clip.x || x > clip.x + clip.width || y < clip.y || y > clip.y + clip.height) return {};
  }
  return stem;
}

std::pair<peach_text_point, peach_text_point> wordAt(SelectionHost& host, peach_text_point point) {
  const int slot = host.resolve(point.node);
  if (slot < 0) return {};
  const int paragraph = paragraphRoot(host, slot);
  const auto* record = host.textRecord(paragraph);
  const std::string_view source = record ? std::string_view(record->utf8, record->len)
                                         : host.text(slot);
  const auto at = toParagraph(host, paragraph, point);
  if (at == SIZE_MAX) return {};
  const auto [start, end] = word(source, at);
  return {fromParagraph(host, paragraph, start), fromParagraph(host, paragraph, end)};
}

// a triple click selects a paragraph through its next hard break, as NSTextView and browsers do,
// across the selectable text of a record or a css block
std::pair<peach_text_point, peach_text_point> paragraphAt(SelectionHost& host, peach_text_point point) {
  const int slot = host.resolve(point.node);
  if (slot < 0) return {};
  const int paragraph = paragraphRoot(host, slot);
  if (peach_layout::inBlockFlow(paragraph)) {
    const int block = selectionBlock(host, paragraph);
    std::vector<int> texts;
    for (int at = block; at >= 0; at = nextNode(host, at, block))
      if (host.kind(at) == PEACH_NODE_TEXT && textSelectionLevel(host, at) == 2 && selectionBlock(host, at) == block)
        texts.push_back(at);
    const auto here = std::find(texts.begin(), texts.end(), slot);
    if (here == texts.end()) return {};
    std::pair<peach_text_point, peach_text_point> range{{host.handle(texts.front()), 0},
        {host.handle(texts.back()), host.text(texts.back()).size()}};
    for (auto at = here;; --at) {
      const std::string_view text = host.text(*at);
      const size_t before = at == here ? std::min(point.offset, text.size()) : text.size();
      const size_t found = before ? text.rfind('\n', before - 1) : std::string_view::npos;
      if (found != std::string_view::npos) {
        range.first = {host.handle(*at), found + 1};
        break;
      }
      if (at == texts.begin()) break;
    }
    for (auto at = here; at != texts.end(); ++at) {
      const std::string_view text = host.text(*at);
      const size_t found = text.find('\n', at == here ? point.offset : 0);
      if (found != std::string_view::npos) {
        range.second = {host.handle(*at), found + 1};
        break;
      }
    }
    return range;
  }
  const auto* record = host.textRecord(paragraph);
  const auto at = toParagraph(host, paragraph, point);
  if (!record || at == SIZE_MAX) return {};
  const std::string_view source(record->utf8, record->len);
  const size_t previous = at ? source.rfind('\n', at - 1) : std::string_view::npos;
  const size_t next = source.find('\n', at);
  return {fromParagraph(host, paragraph, previous == std::string_view::npos ? 0 : previous + 1),
          fromParagraph(host, paragraph, next == std::string_view::npos ? source.size() : next + 1)};
}

constexpr double kAutoscrollFrame = 1000.0 / 60;

// scrolls each scroll container around slot toward a point past its edge, faster the
// farther past, as AppKit and chromium scroll under a held selection drag
bool autoscroll(SelectionHost& host, int slot, double x, double y, double elapsed) {
  if (!std::isfinite(x) || !std::isfinite(y) || !std::isfinite(elapsed) || elapsed <= 0) return false;
  bool moved = false;
  for (int at = host.parent(slot); at >= 0; at = host.parent(at)) {
    if (host.userScrolls(at)) {
      const auto box = host.bounds(at);
      const double past[2] = {x - std::clamp(x, box.x, box.x + box.width),
                              y - std::clamp(y, box.y, box.y + box.height)};
      if (past[0] || past[1]) {
        const auto* d = host.doubles(at);
        const double from[2] = {d[peach_scene::kScrollX], d[peach_scene::kScrollY]};
        double to[2] = {from[0], from[1]};
        for (int axis = 0; axis < 2; ++axis)
          if (past[axis])
            to[axis] += std::copysign(std::min(80 + std::abs(past[axis]) * 12, 2400.0) * elapsed / 1000, past[axis]);
        host.scrollTo(at, to[0], to[1]);
        const auto* now = host.doubles(at);
        moved |= now[peach_scene::kScrollX] != from[0] || now[peach_scene::kScrollY] != from[1];
      }
    }
    if (at == host.container()) break;
  }
  return moved;
}

void extendSelection(SelectionHost& host, TextSelection::Press& press, int hit, double x, double y) {
  int root = textRangeRoot(host, hit);
  if (root >= 0) {
    press.column = host.handle(columnOf(host, root));
  } else if (const int column = host.resolve(press.column); column >= 0) {
    root = nearestParagraph(host, column, x, y);
  }
  if (root < 0) return;
  const auto focus = caretAt(host, root, x, y);
  if (focus.node && !samePoint(focus, host.selection.focus)) textSelectionSet(host, press.fixed, focus);
}
}  // namespace

int peach_core_impl::textSelectionLevel(SelectionHost& host, int slot) {
  if (slot < 0 || host.kind(slot) != PEACH_NODE_TEXT) return 0;
  uint8_t select = PEACH_ENUM_userSelect_auto;
  for (int at = slot; at >= 0; at = textParent(host, at)) {
    if (host.generated(at) || host.hidden(at)) return 0;
    if (select == PEACH_ENUM_userSelect_auto) select = host.userSelect(at);
  }
  if (select != PEACH_ENUM_userSelect_auto) return select == PEACH_ENUM_userSelect_none ? 0 : 2;
  const int root = paragraphRoot(host, slot);
  if (peach_layout::usesCssLayout(root)) return 2;
  // react native's selectable paragraph has a whole-paragraph copy menu.
  const auto* record = host.textRecord(root);
  return record && record->paragraph.selectable ? 1 : 0;
}

int peach_core_impl::textRangeRoot(SelectionHost& host, int hit) {
  return textSelectionLevel(host, hit) == 2 ? paragraphRoot(host, hit) : -1;
}

std::string_view peach_core_impl::textLookupAt(SelectionHost& host, int hit, double x, double y,
                                               bool selectedOnly, peach_rect& box) {
  const int root = textRangeRoot(host, hit);
  if (root < 0) return {};
  const auto hitBox = [&](size_t start, size_t end) {
    for (const auto local : rects(host, root, start, end)) {
      const auto projected = host.projectBox(root, local);
      if (distance(projected, x, y) != 0) continue;
      box = projected;
      return true;
    }
    return false;
  };
  textSelectionRefresh(host);
  for (const auto& [start, end] : textSelectedRanges(host.selection, root))
    if (hitBox(start, end)) return host.selection.text;
  if (selectedOnly) return {};
  const auto [first, last] = wordAt(host, caretAt(host, root, x, y));
  if (!first.node || !last.node) return {};
  const size_t start = toParagraph(host, root, first);
  const size_t end = toParagraph(host, root, last);
  if (end == SIZE_MAX || start >= end || !hitBox(start, end)) return {};
  return textParagraphText(host, root).substr(start, end - start);
}

std::span<const std::pair<size_t, size_t>> peach_core_impl::textSelectedRanges(const TextSelection& selection, int slot) {
  const auto& ranges = selection.ranges;
  if (auto at = ranges.find(slot); at != ranges.end()) return at->second;
  return {};
}

void peach_core_impl::textSelectionRefresh(SelectionHost& host) {
  auto& selection = host.selection;
  if (host.inTransaction()) return;
  if (!selection.anchor.node && selection.ranges.empty()) return;
  if (!std::exchange(selection.dirty, false) && selection.generation == host.transactionGeneration()) return;
  selection.generation = host.transactionGeneration();
  auto old = std::move(selection.ranges);
  selection.ranges.clear();
  selection.text.clear();
  auto start = selection.anchor;
  auto end = selection.focus;
  int first = selectionSlot(host, start), last = selectionSlot(host, end);
  if (first < 0 || last < 0) {
    selection.anchor = selection.focus = {};
    selection.press.reset();
    selection.handles = false;
    if (start.node) host.selectionChanged();
  }
  else {
    if (before(host, last, end.offset, first, start.offset)) {
      std::swap(first, last);
      std::swap(start, end);
    }
    int previousBlock = -1;
    for (int slot = first; slot >= 0;) {
      const bool skip = slot == first && start.offset == SIZE_MAX;
      const auto& source = host.text(slot);
      if (!skip && !source.empty() && host.kind(slot) == PEACH_NODE_TEXT &&
          textSelectionLevel(host, slot) == 2) {
        const size_t from = slot == first ? characterOffset(source, start.offset) : 0;
        const size_t to = slot == last ? characterOffset(source, end.offset) : source.size();
        if (from < to) {
          const int paragraph = paragraphRoot(host, slot);
          const int block = selectionBlock(host, paragraph);
          if (previousBlock >= 0 && block != previousBlock) selection.text += '\n';
          previousBlock = block;
          selection.text.append(source.substr(from, to - from));
          if (const auto* record = host.textRecord(paragraph); record && !peach_layout::inBlockFlow(paragraph)) {
            for (size_t index = 0; index < record->run_count; ++index) {
              const auto& run = record->runs[index];
              if (run.kind != PEACH_TEXT_RUN_TEXT || run.node != host.handle(slot)) continue;
              appendRange(selection.ranges[paragraph], run.start + from, run.start + to);
              break;
            }
          } else {
            appendRange(selection.ranges[slot], from, to);
          }
        }
      }
      if (slot == last && end.offset != SIZE_MAX) break;
      if (const int child = host.firstChild(slot); !skip && child >= 0) {
        slot = child;
        continue;
      }
      while (slot >= 0 && slot != last && host.nextSibling(slot) < 0)
        slot = textParent(host, slot);
      if (slot == last || slot < 0) break;
      slot = host.nextSibling(slot);
    }
  }
  for (const auto& [slot, ranges] : selection.ranges) {
    const auto previous = old.find(slot);
    if (previous == old.end() || previous->second != ranges)
      host.invalidateTextPaint(slot);
  }
  for (const auto& [slot, ranges] : old)
    if (!selection.ranges.contains(slot) && host.live(slot))
      host.invalidateTextPaint(slot);
}

peach_status peach_core_impl::textSelectionSet(SelectionHost& host,
    peach_text_point anchor, peach_text_point focus) {
  if (host.inTransaction()) return PEACH_E_STATE;
  host.settleLayout();
  if ((anchor.node || focus.node) &&
      (selectionSlot(host, anchor) < 0 || selectionSlot(host, focus) < 0)) return PEACH_E_STALE_HANDLE;
  auto& selection = host.selection;
  if (samePoint(selection.anchor, anchor) && samePoint(selection.focus, focus)) return PEACH_OK;
  selection.anchor = anchor;
  selection.focus = focus;
  selection.dirty = true;
  textSelectionRefresh(host);
  host.selectionChanged();
  host.requestFrame();
  return PEACH_OK;
}

bool peach_core_impl::textSelectionCopy(SelectionHost& host) {
  textSelectionRefresh(host);
  const auto& text = host.selection.text;
  return !text.empty() && host.copyText(text);
}

TextPointer peach_core_impl::textSelectionPointer(SelectionHost& host, peach_pointer_phase phase,
    const peach_pointer_point& point, int hit, double time) {
  auto& selection = host.selection;
  if (point.stationary) return TextPointer::Pass;
  const bool touch = host.device().personality != PEACH_PERSONALITY_NONE;
  if (phase == PEACH_POINTER_DOWN) {
    if (selection.press && selection.press->pointer != point.pointer) {
      selection.press.reset();
      return TextPointer::Pass;
    }
    if (touch && selection.handles) {
      peach_rect start{}, end{};
      const auto visible = selectionHandles(host, &start, &end);
      const auto hitHandle = [&](peach_rect stem) {
        const double dx = point.x - (stem.x + stem.width / 2);
        const double dy = point.y - (stem.y + stem.height + 5.25);
        return dx * dx + dy * dy <= 22 * 22;
      };
      const bool first = (visible & 1) && hitHandle(start);
      const bool last = (visible & 2) && hitHandle(end);
      if (first || last) {
        const int a = host.resolve(selection.anchor.node), b = host.resolve(selection.focus.node);
        if (a >= 0 && b >= 0) {
          const bool backward = before(host, b, selection.focus.offset, a, selection.anchor.offset);
          const auto moving = first == backward ? selection.focus : selection.anchor;
          const auto fixed = first == backward ? selection.anchor : selection.focus;
          const int movingSlot = first == backward ? b : a;
          selection.press = TextSelection::Press{moving, fixed,
            host.handle(columnOf(host, movingSlot)),
            point.pointer, 1, point.x, point.y, time, true, true, true, true};
          return TextPointer::Consume;
        }
      }
    }
    auto caret = peach_text_point{};
    const int root = textRangeRoot(host, hit);
    if (root >= 0) caret = caretAt(host, root, point.x, point.y);
    selection.press.reset();
    selection.handles = false;
    if (!caret.node) {
      if (selection.anchor.node) textSelectionSet(host, {}, {});
      selection.clickCount = 0;
      return TextPointer::Pass;
    }
    const bool repeated = selection.lastClick.node &&
        time - selection.lastClickTime <= (touch ? 320 : 500) &&
        std::hypot(point.x - selection.lastClickX, point.y - selection.lastClickY) <= (touch ? 24 : 4);
    const uint32_t clicks = repeated ? selection.clickCount % 3 + 1 : 1;
    selection.press = TextSelection::Press{caret, caret, host.handle(columnOf(host, root)),
        point.pointer, clicks, point.x, point.y, time, touch};
    if (clicks == 1) {
      textSelectionSet(host, caret, caret);
    } else {
      const auto range = clicks == 3 ? paragraphAt(host, caret) : wordAt(host, caret);
      if (range.first.node && range.second.node) {
        textSelectionSet(host, range.first, range.second);
        selection.press->fixed = range.first;
        selection.press->dragging = true;
        selection.handles = touch;
      }
    }
    if (touch) host.requestFrame();
    return TextPointer::Pass;
  }
  if (!selection.press || selection.press->pointer != point.pointer) return TextPointer::Pass;
  auto& press = *selection.press;
  const double moved = std::hypot(point.x - press.x, point.y - press.y);
  if (phase == PEACH_POINTER_CANCEL) {
    selection.press.reset();
    return TextPointer::Pass;
  }
  const double threshold = press.touch ? 10 : 3;
  if (phase == PEACH_POINTER_MOVE && !press.dragging && moved >= threshold) {
    if (press.touch) {
      selection.press.reset();
      return TextPointer::Pass;
    }
    press.dragging = true;
  }
  if (press.dragging && phase == PEACH_POINTER_MOVE && (press.extending || moved >= threshold)) {
    press.extending = true;
    extendSelection(host, press, hit, point.x, point.y);
    press.lastX = point.x;
    press.lastY = point.y;
    if (!std::isfinite(press.scrollAt)) {
      press.scrollAt = time + kAutoscrollFrame;
      host.requestFrame();
    }
  }
  const auto result = !press.dragging ? TextPointer::Pass
      : press.cancelledArena ? TextPointer::Consume : TextPointer::Cancel;
  press.cancelledArena |= press.dragging;
  if (phase == PEACH_POINTER_UP) {
    if (moved < threshold && time - press.time < 500) {
      selection.lastClick = press.start;
      selection.lastClickTime = time;
      selection.lastClickX = point.x;
      selection.lastClickY = point.y;
      selection.clickCount = press.clicks;
    } else {
      selection.clickCount = 0;
      selection.lastClick = {};
    }
    selection.press.reset();
  }
  return result;
}

double peach_core_impl::textSelectionNextFrame(const TextSelection& selection) {
  const auto& press = selection.press;
  return !press ? std::numeric_limits<double>::infinity()
      : press->dragging ? press->scrollAt
      : press->touch ? press->time + 500
      : std::numeric_limits<double>::infinity();
}

void peach_core_impl::textSelectionFrame(SelectionHost& host, double time) {
  if (!host.selection.press || !(time >= textSelectionNextFrame(host.selection))) return;
  auto& selection = host.selection;
  auto& press = *selection.press;
  if (press.dragging) {
    const int focus = host.resolve(selection.focus.node);
    const double elapsed = std::clamp(time - press.scrollAt + kAutoscrollFrame, 0.0, 50.0);
    if (focus < 0 || !autoscroll(host, focus, press.lastX, press.lastY, elapsed)) {
      press.scrollAt = std::numeric_limits<double>::infinity();
      return;
    }
    extendSelection(host, press, -1, press.lastX, press.lastY);
    press.scrollAt = time + kAutoscrollFrame;
    host.requestFrame();
    return;
  }
  if (selectionSlot(host, press.start) < 0) {
    selection.press.reset();
    return;
  }
  const auto [start, end] = wordAt(host, press.start);
  if (!start.node || !end.node) {
    selection.press.reset();
    return;
  }
  textSelectionSet(host, start, end);
  selection.handles = true;
  press.fixed = start;
  press.dragging = true;
}

bool peach_core_impl::textSelectionKey(SelectionHost& host, const peach_key_event& key) {
  auto& selection = host.selection;
  if (!key.key && key.key_len) return false;
  const std::string_view name(key.key ? key.key : "", key.key_len);
  if (name == "Escape" && selection.anchor.node) {
    selection.handles = false;
    textSelectionSet(host, {}, {});
    return true;
  }
  if (!(key.modifiers & PEACH_KEY_SHIFT) || !selection.anchor.node) return false;
  const int slot = selectionSlot(host, selection.focus);
  if (slot < 0 || host.kind(slot) != PEACH_NODE_TEXT) return false;
  auto focus = selection.focus;
  if (name == "ArrowLeft" || name == "ArrowRight") {
    const bool forward = name == "ArrowRight";
    const auto offsets = boundaries(host.text(slot));
    const auto at = std::lower_bound(offsets.begin(), offsets.end(), focus.offset);
    if (at != offsets.end() && (forward ? at + 1 != offsets.end() : at != offsets.begin())) {
      focus.offset = forward ? *std::next(at) : *std::prev(at);
    } else {
      int previous = -1;
      for (int node = host.root(); node >= 0; node = nextNode(host, node)) {
        if (node == slot && !forward) break;
        if (host.kind(node) != PEACH_NODE_TEXT || host.text(node).empty() ||
            textSelectionLevel(host, node) != 2) continue;
        if (forward && before(host, slot, focus.offset, node, 0)) {
          previous = node;
          break;
        }
        if (!forward) previous = node;
      }
      if (previous >= 0)
        focus = {host.handle(previous), forward ? 0 : host.text(previous).size()};
    }
  } else if (name == "ArrowUp" || name == "ArrowDown") {
    const auto box = caretRect(host, focus, false);
    if (box.height <= 0) return false;
    const double y = name == "ArrowDown" ? box.y + box.height + 1 : box.y - 1;
    const int root = nearestParagraph(host, columnOf(host, slot), box.x, y);
    if (root >= 0) {
      const auto next = caretAt(host, root, box.x, y);
      if (next.node) focus = next;
    }
  } else return false;
  selection.handles = false;
  textSelectionSet(host, selection.anchor, focus);
  return true;
}

size_t peach_core_impl::selectionHighlights(SelectionHost& host, int slot,
    peach_rect* out, size_t capacity) {
  size_t count = 0;
  for (const auto& [start, end] : textSelectedRanges(host.selection, slot)) {
    const auto boxes = rects(host, slot, start, end);
    for (const auto& box : boxes) {
      if (out && count < capacity) out[count] = box;
      ++count;
    }
  }
  return count;
}

uint32_t peach_core_impl::selectionHandles(SelectionHost& host, peach_rect* start, peach_rect* end) {
  if (!start || !end) return 0;
  const auto& selection = host.selection;
  if (!selection.handles || selection.ranges.empty()) return 0;
  auto a = selection.anchor, b = selection.focus;
  const int first = selectionSlot(host, a), last = selectionSlot(host, b);
  if (first < 0 || last < 0) return 0;
  if (before(host, last, b.offset, first, a.offset)) std::swap(a, b);
  *start = handleRect(host, a, false);
  *end = handleRect(host, b, true);
  return (start->height > 0 ? 1 : 0) | (end->height > 0 ? 2 : 0);
}

size_t peach_core_impl::selectionIO(SelectionHost& host, uint32_t command,
    const uint8_t* request, size_t requestSize, uint8_t* reply, size_t replySize) {
  std::array<uint64_t, 4> points;
  if (command == 0) {
    if (!request || requestSize != sizeof points) return 0;
    std::memcpy(points.data(), request, sizeof points);
    if ((points[1] > SIZE_MAX && points[1] != UINT64_MAX) ||
        (points[3] > SIZE_MAX && points[3] != UINT64_MAX)) return 0;
    const auto offset = [](uint64_t value) { return value == UINT64_MAX ? SIZE_MAX : size_t(value); };
    return textSelectionSet(host, {points[0], offset(points[1])},
        {points[2], offset(points[3])}) == PEACH_OK;
  }
  host.settleLayout();
  textSelectionRefresh(host);
  const auto& selection = host.selection;
  if (command == 1) {
    const auto offset = [](size_t value) { return value == SIZE_MAX ? UINT64_MAX : uint64_t(value); };
    points = {selection.anchor.node, offset(selection.anchor.offset),
              selection.focus.node, offset(selection.focus.offset)};
    if (reply && replySize >= sizeof points) std::memcpy(reply, points.data(), sizeof points);
    return sizeof points;
  }
  if (command == 3 || command == 4) {
    int anchorSlot = selection.anchor.node ? host.resolve(selection.anchor.node) : -1;
    if (anchorSlot < 0) {
      const int root = host.root();
      for (int at = root; at >= 0; at = nextNode(host, at, root)) {
        if (host.kind(at) != PEACH_NODE_TEXT || host.textSpan(at) || !paragraphLength(host, at) ||
            textSelectionLevel(host, at) != 2) continue;
        const auto box = host.bounds(at);
        if (box.width > 0 && box.height > 0) {
          anchorSlot = at;
          break;
        }
      }
    }
    if (anchorSlot < 0) return 0;
    const auto units = textSelectionScope(host, anchorSlot);
    if (units.empty()) return 0;
    if (command == 4) return 1;
    const int first = units.front().slot;
    const int last = units.back().slot;
    return textSelectionSet(host, {host.handle(first), 0},
        {host.handle(last), paragraphLength(host, last)}) == PEACH_OK;
  }
  if (command != 2) return 0;
  if (reply && replySize >= selection.text.size())
    std::memcpy(reply, selection.text.data(), selection.text.size());
  return selection.text.size();
}

std::vector<SelectionUnit> peach_core_impl::textSelectionScope(SelectionHost& host, int slot) {
  host.settleLayout();
  const int paragraph = paragraphRoot(host, slot);
  int scope = host.root();
  for (int at = textParent(host, paragraph); at >= 0; at = textParent(host, at)) {
    if (host.integers(at)[kFlags] & kOverflowClip) {
      scope = at;
      break;
    }
  }
  std::vector<SelectionUnit> units;
  int previousBlock = -1;
  for (int at = scope; at >= 0; at = nextNode(host, at, scope)) {
    if (host.kind(at) != PEACH_NODE_TEXT || host.textSpan(at) || !paragraphLength(host, at) ||
        textSelectionLevel(host, at) != 2) continue;
    const auto box = host.bounds(at);
    if (box.width <= 0 || box.height <= 0) continue;
    const int block = selectionBlock(host, at);
    units.push_back({at, previousBlock >= 0 && block != previousBlock});
    previousBlock = block;
  }
  return units;
}

std::string_view peach_core_impl::textParagraphText(SelectionHost& host, int paragraph) {
  if (peach_layout::inBlockFlow(paragraph)) return host.text(paragraph);
  const auto* record = host.textRecord(paragraph);
  return record ? std::string_view(record->utf8, record->len) : std::string_view();
}

size_t peach_core_impl::textParagraphCaret(SelectionHost& host, int paragraph, double x, double y) {
  if (peach_layout::inBlockFlow(paragraph)) {
    size_t byte = 0;
    return host.inlineCaret(paragraph, x, y, &byte) ? byte : SIZE_MAX;
  }
  const auto* record = host.textRecord(paragraph);
  if (!record || !record->len) return SIZE_MAX;
  const auto boxes = rects(host, paragraph, 0, record->len);
  if (boxes.empty()) return SIZE_MAX;
  const auto closest = std::min_element(boxes.begin(), boxes.end(), [&](const auto& a, const auto& b) {
    return distance(a, x, y) < distance(b, x, y);
  });
  return recordCaret(host, paragraph, *record, boundaries({record->utf8, record->len}), *closest, x, y);
}

std::vector<peach_rect> peach_core_impl::textParagraphRects(SelectionHost& host, int paragraph,
                                                            size_t start, size_t end) {
  return rects(host, paragraph, start, end);
}
