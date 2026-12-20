#include "scene_bookkeeping.h"
#include "scene_slots.h"
#include "style/gradient_style.h"
#include "../paint/paint_facts.h"
#include <emscripten/emscripten.h>

namespace {
peach_scene::Bookkeeping bookkeeping;
}

extern "C" int peach_paint_admission_matches(int slot);
extern "C" void peach_paint_admission_drop(int slot);
extern "C" void peach_paint_classify_current(int slot);
extern "C" int peach_paint_pins_style(int slot);
extern "C" __attribute__((weak)) void peach_paint_flush_memo(int active);
extern "C" double peach_paint_generation() { return bookkeeping.generation(); }
extern "C" double peach_paint_floor() { return bookkeeping.floor(); }
extern "C" void peach_scene_bookkeeping_invalidate(int slot) {
  if (slot < 0) return;
  bookkeeping.invalidate(slot);
}

extern "C" void peach_scene_bookkeeping_frame(double* config) {
  bookkeeping.bindFrame(config);
}

extern "C" double* peach_scene_bookkeeping_clock() {
  return bookkeeping.clock();
}
extern "C" double peach_scene_bookkeeping_read(int column) {
  if (column < 0 || column >= 4) return 0;
  return bookkeeping.clock()[column];
}
extern "C" void peach_scene_bookkeeping_batch(int begin) {
  bookkeeping.batch(begin != 0);
}
extern "C" EMSCRIPTEN_KEEPALIVE double peach_scene_bookkeeping_mark(int slot, int kind) {
  if (kind != 3 && kind != 4 && slot < 0) return 0;
  if (kind == 0) peach_paint_admission_drop(slot);
  if (kind == 5 && !(peach_paint::nodeFacts(slot).flags & peach_paint::kNodePromoted)) kind = 2;
  return bookkeeping.mark(slot, kind);
}
extern "C" EMSCRIPTEN_KEEPALIVE void peach_scene_bookkeeping_reset(int slot, int fresh) {
  if (slot < 0) return;
  bookkeeping.reset(slot, fresh != 0);
}
extern "C" double peach_scene_bookkeeping_reset_bulk(const int32_t* slots, size_t count, int fresh) {
  if (!slots && count) return 0;
  return bookkeeping.resetBulk(slots, count, fresh != 0);
}
extern "C" void peach_scene_bookkeeping_stamp(int slot) {
  if (slot < 0) return;
  bookkeeping.stamp(slot);
}
extern "C" void peach_scene_bookkeeping_admission(int slot, int present) {
  if (slot < 0) return;
  bookkeeping.admission(slot, present != 0);
}
extern "C" void peach_scene_bookkeeping_drop_below(int slot) {
  if (slot < 0) return;
  bookkeeping.dropBelow(slot, peach_paint_admission_drop);
}
extern "C" void peach_scene_bookkeeping_flush(int root, int fresh, int self) {
  if (root < 0) return;
  if (peach_paint_flush_memo) peach_paint_flush_memo(1);
  bookkeeping.flush(root, fresh != 0, peach_paint_classify_current,
                    [root, self](int slot) { return (self || slot != root) && peach_paint_pins_style(slot); });
  if (peach_paint_flush_memo) peach_paint_flush_memo(0);
}
extern "C" EMSCRIPTEN_KEEPALIVE void peach_scene_bookkeeping_refresh() {
  bookkeeping.refresh([](int slot) { return peach_paint_admission_matches(slot) != 0; });
}

namespace {
unsigned styleFamiliesToSample(const peach_core_scene::NodeRecord* node, int slot,
                               unsigned families) {
  if (!node || peach_paint::styleFacts(slot).laneIdentity) return families;
  return families & (~unsigned(node->styleFamilyReady) | node->styleFamilySampled);
}
}

unsigned peach_core_scene::styleFamiliesToSample(int slot, unsigned families) {
  auto& table = peach_core_scene::sceneSlots();
  const auto* node = slot >= 0 && size_t(slot) < table.capacity()
      ? table.record(table.handle(slot)) : nullptr;
  return ::styleFamiliesToSample(node, slot, families);
}

extern "C" int peach_style_family_cache(int slot, unsigned family, int operation) {
  enum Operation { needsSample, needsClear, invalidate, hasSample };
  if (operation == invalidate && family == 127) peach_style_store::gradientInvalidate(slot);
  auto& table = peach_core_scene::sceneSlots();
  auto* node = slot >= 0 && size_t(slot) < table.capacity() ? table.record(table.handle(slot)) : nullptr;
  if (!node) return operation == needsSample || operation == needsClear;
  switch (operation) {
    case needsSample:
      return styleFamiliesToSample(node, slot, family) != 0;
    case needsClear:
      if (node->styleFamilyPresent & family) return 1;
      node->styleFamilyReady |= family;
      node->styleFamilySampled &= ~family;
      return 0;
    case invalidate:
      node->styleFamilyReady &= ~family;
      return 0;
    case hasSample:
      return (node->styleFamilySampled & family) != 0;
    default:
      return 0;
  }
}
