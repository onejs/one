#include "../core/dom_host.h"
#include "../peach_core_dom_text.h"
#include "../peach_core_gesture.h"
#include "../peach_core_mount.h"
#include "../style/transform_style.h"
#include "../text/text_record.h"

#include <algorithm>
#include <cstring>

using namespace peach_core_impl;

namespace {
class ClosureSelectionHost final : public ClosureDomHost<SelectionHost> {
 public:
  explicit ClosureSelectionHost(peach_core* core) : ClosureDomHost(core, core->active->selection) {}

  uint64_t transactionGeneration() const override { return core_->active->transactionGeneration; }
  uint8_t userSelect(int slot) const override { return core_->cold[slot].userSelect; }
  bool hidden(int slot) override { return hitStyle(core_, slot).input.hidden; }
  bool textSpan(int slot) override { return peach_core_impl::textSpan(core_, slot); }
  const peach_text_record* textRecord(int slot) override { return peach_core_impl::textRecord(core_, slot); }
#ifndef PEACH_NO_INLINE_LAYOUT
  peach_status rangeRects(int slot, size_t start, size_t end, peach_rect* out, size_t capacity,
                         size_t* count) override {
    return peach_text_range_rects(core_, handle(slot), start, end, out, capacity, count);
  }
#endif
  bool localPoint(int slot, double& x, double& y) override {
    return transformStyleLocalPoint(core_, slot, x, y);
  }
  bool inlineCaret(int slot, double x, double y, size_t* byte) override {
    return painterInlineCaret(core_, slot, x, y, byte);
  }
  size_t paragraphHit(int slot, const peach_text_record& record, double width, double height,
                      double x, double y) override {
    size_t run = SIZE_MAX, hit = SIZE_MAX;
    if (const auto* shaper = textShaper(core_))
      shaper->hit(shaper->user, &record, width, height, x, y, &run, &hit);
    else
      painterTextHit(core_, slot, x, y, &hit);
    return hit;
  }
  peach_rect bounds(int slot) override {
    peach_rect box{};
    peach_node_bounding_client_rect(core_, handle(slot), &box);
    return box;
  }
  peach_rect projectBox(int slot, peach_rect box) override { return projectNodeBox(core_, slot, box); }
  void invalidateTextPaint(int slot) override { queueCssTextPaint(core_, slot, CssTextPaint::Face); }
  void selectionChanged() override {
    event(core_, {PEACH_EVENT_TEXT_SELECT, core_->active->surface, PEACH_NODE_NONE, core_->active->time});
  }
  bool copyText(std::string_view text) override {
    const auto& client = core_->active->focus.client;
    if (!client.copy) return false;
    client.copy(client.user, text.data(), text.size());
    return true;
  }
  void scrollTo(int slot, double x, double y) override { peach_core_scroll_to(core_, handle(slot), x, y, 0); }
  // overflow: hidden scrolls only from script, as chromium leaves it out of selection autoscroll
  bool userScrolls(int slot) override {
    if (core_->table->slot(slot).kind == PEACH_NODE_SCROLL) return true;
    const auto* css = cssScrollFor(core_, slot);
    return css && css->userAxes;
  }
};
}  // namespace

namespace peach_core_impl {
std::span<const std::pair<size_t, size_t>> textSelectedRanges(peach_core* core, int slot) {
  return textSelectedRanges(core->active->selection, slot);
}

void textSelectionRefresh(peach_core* core) {
  ClosureSelectionHost host(core);
  textSelectionRefresh(host);
}

peach_status textSelectionSet(peach_core* core, peach_surface surface,
    peach_text_point anchor, peach_text_point focus) {
  const SurfaceScope scope(core, surface);
  if (!scope) return PEACH_E_INVALID;
  ClosureSelectionHost host(core);
  return textSelectionSet(host, anchor, focus);
}

bool textSelectionCopy(peach_core* core) {
  ClosureSelectionHost host(core);
  return textSelectionCopy(host);
}

TextPointer textSelectionPointer(peach_core* core, peach_pointer_phase phase,
    const peach_pointer_point& point, int hit, double time) {
  ClosureSelectionHost host(core);
  return textSelectionPointer(host, phase, point, hit, time);
}

double textSelectionNextFrame(peach_core* core) {
  return textSelectionNextFrame(core->active->selection);
}

void textSelectionFrame(peach_core* core, double time) {
  ClosureSelectionHost host(core);
  textSelectionFrame(host, time);
}

bool textSelectionKey(peach_core* core, const peach_key_event& key) {
  ClosureSelectionHost host(core);
  return textSelectionKey(host, key);
}
}  // namespace peach_core_impl

extern "C" size_t peach_selection_highlights(peach_core* core, peach_node paragraph,
    peach_rect* out, size_t capacity) {
  const SurfaceScope scope(core, paragraph);
  const int slot = scope ? slotOf(core, paragraph) : -1;
  if (slot < 0) return 0;
  ClosureSelectionHost host(core);
  return selectionHighlights(host, slot, out, capacity);
}

extern "C" uint32_t peach_input_hover_text(peach_core* core, peach_surface surface) {
  const SurfaceScope scope(core, surface);
  if (!scope || !core->active->hoverTarget) return 0;
  ClosureSelectionHost host(core);
  return textRangeRoot(host, slotOf(core, core->active->hoverTarget)) >= 0;
}

extern "C" size_t peach_mount_text_lookup(peach_core* core, peach_surface surface, double x, double y,
    int selectedOnly, peach_rect* box, char* out, size_t capacity) {
  const SurfaceScope scope(core, surface);
  if (!scope || !box) return 0;
  const int hit = slotOf(core, peach_mount_hit_test(core, surface, x, y));
  ClosureSelectionHost host(core);
  const auto text = textLookupAt(host, hit, x, y, selectedOnly != 0, *box);
  if (out && text.size() <= capacity && !text.empty()) std::memcpy(out, text.data(), text.size());
  return text.size();
}

extern "C" int peach_text_selectable(peach_core* core, peach_node paragraph) {
  const SurfaceScope scope(core, paragraph);
  const int slot = scope ? slotOf(core, paragraph) : -1;
  if (slot < 0) return 0;
  ClosureSelectionHost host(core);
  return textSelectionLevel(host, slot);
}

extern "C" size_t peach_text_selection_scope(peach_core* core, peach_node paragraph, peach_node* out,
    uint8_t* breaks, size_t cap) {
  const SurfaceScope scope(core, paragraph);
  const int slot = scope ? slotOf(core, paragraph) : -1;
  if (slot < 0) return 0;
  ClosureSelectionHost host(core);
  const auto units = textSelectionScope(host, slot);
  for (size_t index = 0; index < std::min(cap, units.size()); ++index) {
    out[index] = host.handle(units[index].slot);
    breaks[index] = units[index].breakBefore;
  }
  return units.size();
}

extern "C" size_t peach_text_paragraph_text(peach_core* core, peach_node paragraph, char* out, size_t cap) {
  const SurfaceScope scope(core, paragraph);
  const int slot = scope ? slotOf(core, paragraph) : -1;
  if (slot < 0) return 0;
  ClosureSelectionHost host(core);
  const auto text = textParagraphText(host, slot);
  if (out) std::memcpy(out, text.data(), std::min(cap, text.size()));
  return text.size();
}

extern "C" peach_status peach_text_paragraph_caret(peach_core* core, peach_node paragraph, double x,
    double y, size_t* byte) {
  const SurfaceScope scope(core, paragraph);
  const int slot = scope ? slotOf(core, paragraph) : -1;
  if (slot < 0 || !byte) return PEACH_E_INVALID;
  ClosureSelectionHost host(core);
  *byte = textParagraphCaret(host, slot, x, y);
  return PEACH_OK;
}

extern "C" peach_status peach_text_paragraph_rects(peach_core* core, peach_node paragraph, size_t start,
    size_t end, peach_rect* out, size_t cap, size_t* count) {
  const SurfaceScope scope(core, paragraph);
  const int slot = scope ? slotOf(core, paragraph) : -1;
  if (slot < 0 || !count || (!out && cap)) return PEACH_E_INVALID;
  ClosureSelectionHost host(core);
  const auto boxes = textParagraphRects(host, slot, start, end);
  std::copy_n(boxes.begin(), std::min(cap, boxes.size()), out);
  *count = boxes.size();
  return PEACH_OK;
}

extern "C" uint32_t peach_selection_handles(peach_core* core, peach_surface surface,
    peach_rect* start, peach_rect* end) {
  const SurfaceScope scope(core, surface);
  if (!scope) return 0;
  ClosureSelectionHost host(core);
  return selectionHandles(host, start, end);
}

extern "C" int peach_selection_copy(peach_core* core, peach_surface surface) {
  const SurfaceScope scope(core, surface);
  return scope && textSelectionCopy(core);
}

extern "C" int peach_selection_dragging(peach_core* core, peach_surface surface) {
  const SurfaceScope scope(core, surface);
  return scope && core->active->selection.press && core->active->selection.press->dragging;
}

extern "C" size_t peach_selection_io(peach_core* core, peach_surface surface, uint32_t command,
    const uint8_t* request, size_t requestSize, uint8_t* reply, size_t replySize) {
  const SurfaceScope scope(core, surface);
  if (!scope) return 0;
  ClosureSelectionHost host(core);
  return selectionIO(host, command, request, requestSize, reply, replySize);
}
