#include "style_store.h"
#include "backdrop_style.h"
#include "border_style.h"
#include "effect_style.h"
#include "gradient_style.h"
#include "layout_style.h"
#include "shadow_style.h"
#include "text_style.h"
#include "transform_style.h"
#include "visual_style.h"
#include <algorithm>

namespace peach_style_store {

namespace {
double g_input[kStyleBufferLength]{};
double g_output[kStyleBufferLength]{};
char g_textInput[kStyleTextCapacity]{};
size_t g_capacity = 0;
std::vector<uint8_t> g_slotStyleMask;
bool g_retireLayoutActive = true;
}  // namespace

void DamageOutsets::expand(double l, double t, double r, double b) {
  if (l > left) left = l;
  if (t > top) top = t;
  if (r > right) right = r;
  if (b > bottom) bottom = b;
}

void DamageOutsets::blur(double x, double y, double radius) {
  if (radius <= 0 && x == 0 && y == 0) return;
  expand(std::max(0.0, radius - x), std::max(0.0, radius - y),
         std::max(0.0, radius + x), std::max(0.0, radius + y));
}

double* inputBuffer() { return g_input; }
double* outputBuffer() { return g_output; }
char* textInputBuffer() { return g_textInput; }

void ensureCapacity(size_t capacity) {
  if (capacity > g_capacity) g_capacity = capacity;
  if (g_slotStyleMask.size() < g_capacity) g_slotStyleMask.resize(g_capacity, 0);
  ensureBackdropCapacity(g_capacity);
  ensureGradientCapacity(g_capacity);
  ensureTransformCapacity(g_capacity);
  ensureShadowCapacity(g_capacity);
  ensureEffectCapacity(g_capacity);
}

void markStyleRecordSlot(int slot, uint8_t bit) {
  if (slot < 0) return;
  const size_t idx = static_cast<size_t>(slot);
  if (idx >= g_slotStyleMask.size()) g_slotStyleMask.resize(idx + 1, 0);
  g_slotStyleMask[idx] |= bit;
}

void unmarkStyleRecordSlot(int slot, uint8_t bit) {
  if (slotStyleFamilyMask(slot) & bit) g_slotStyleMask[slot] &= ~bit;
}

uint8_t slotStyleFamilyMask(int slot) {
  return slot >= 0 && static_cast<size_t>(slot) < g_slotStyleMask.size()
      ? g_slotStyleMask[static_cast<size_t>(slot)] : 0;
}

void retireStyleBatch(bool begin) {
  g_retireLayoutActive = !begin || hasAnyLayoutSlot();
}

void retireStyleRecords(int slot) {
  if (slot < 0) return;
  const size_t idx = static_cast<size_t>(slot);
  const uint8_t mask = idx < g_slotStyleMask.size() ? g_slotStyleMask[idx] : 0;
  if (mask) {
    g_slotStyleMask[idx] = 0;
    if (mask & kStyleFamilyBackdrop) retireBackdropSlot(slot);
    if (mask & kStyleFamilyGradient) retireGradientSlot(slot);
    if (mask & kStyleFamilyTransform) retireTransformSlot(slot);
    if (mask & kStyleFamilyShadow) retireShadowSlot(slot);
    if (mask & kStyleFamilyEffect) retireEffectSlot(slot);
    if (mask & kStyleFamilyPresentedBorder) retireBorderPresentation(slot);
  }
  if (g_retireLayoutActive) retireLayoutSlot(slot);
}

void retireStyleRecordsBulk(const int32_t* slots, size_t count) {
  const size_t maskSize = g_slotStyleMask.size();
  const bool retireLayout = g_retireLayoutActive;
  for (size_t i = 0; i < count; ++i) {
    const int slot = slots[i];
    if (slot < 0) continue;
    const size_t idx = static_cast<size_t>(slot);
    if (idx < maskSize) {
      const uint8_t mask = g_slotStyleMask[idx];
      if (mask) {
        g_slotStyleMask[idx] = 0;
        if (mask & kStyleFamilyBackdrop) retireBackdropSlot(slot);
        if (mask & kStyleFamilyGradient) retireGradientSlot(slot);
        if (mask & kStyleFamilyTransform) retireTransformSlot(slot);
        if (mask & kStyleFamilyShadow) retireShadowSlot(slot);
        if (mask & kStyleFamilyEffect) retireEffectSlot(slot);
        if (mask & kStyleFamilyPresentedBorder) retireBorderPresentation(slot);
      }
    }
    if (retireLayout) retireLayoutSlot(slot);
  }
}

bool boxPaintsAtMostFill(int borderSlot, int visualSlot, int shadowSlot, int effectSlot,
                        int backdropSlot, int flags) {
  const EffectRecord& effect = effectRecord(effectSlot);
  if (effect.glass || effect.glassEdge || effect.tenantBlur || effect.androidRipple ||
      effect.androidSwitch || effect.clips() ||
      (!effect.filterOps.empty() && !(flags & 64)) ||
      backdropRecord(backdropSlot).warp || (!(flags & 4) && backdropFilterPresent(backdropSlot)) ||
      visualOutlineWidth(visualSlot) > 0)
    return false;
  const ShadowReach shadow = shadowReach(shadowSlot);
  if (shadow.boxShadow || ((flags & 16) && shadow.elevation > 0)) return false;
  const bool dark = (flags & 32) != 0;
  if (!(flags & 2) && (flags & 8) && shadow.legacy) {
    double path[5];
    if (!(flags & 1) || !shadowCastsFromPath(borderSlot, dark) ||
        borderShadowPath(borderSlot, path) == 2)
      return false;
  }
  const BorderBox box = borderBox(borderSlot, dark);
  return box.widths[0] <= 0 && box.widths[1] <= 0 && box.widths[2] <= 0 && box.widths[3] <= 0;
}

}  // namespace peach_style_store
