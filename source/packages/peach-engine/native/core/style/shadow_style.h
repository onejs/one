#ifndef PEACH_CORE_STYLE_SHADOW_STYLE_H_
#define PEACH_CORE_STYLE_SHADOW_STYLE_H_

#include <stddef.h>

#include <stdint.h>
#include <vector>
#include <vector>

struct peach_style_entry;
namespace peach_paint { struct PaintStyleFacts; }

namespace peach_style_store {

struct BoxShadowItem {
  double offsetX = 0, offsetY = 0, blur = 0, spread = 0;
  float light[4] = {0, 0, 0, 1}, dark[4] = {0, 0, 0, 1};
  bool inset = false;
  int colorExplicit = 0;
};

template <typename Entry>
BoxShadowItem numericBoxShadow(const Entry* entries) {
  BoxShadowItem box{entries[1].value[0], entries[2].value[0], entries[3].value[0],
                    entries[4].value[0], {}, {}, entries[0].value[1] != 0, 2};
  for (int channel = 0; channel < 4; ++channel) {
    box.light[channel] = static_cast<float>(entries[5].value[channel]);
    box.dark[channel] = static_cast<float>(entries[6].value[channel]);
  }
  return box;
}

void appendNumericBoxShadow(std::vector<peach_style_entry>& out, uint32_t field,
                            double x, double y, double blur, double spread, bool inset,
                            const double* light, const double* dark);

void readBoxShadows(const peach_style_entry* entry, size_t count, std::vector<BoxShadowItem>& out, bool react = false);
bool boxShadowRecordValid(const peach_style_entry* entry, size_t count);

bool stageShadowStyle(int slot, const peach_paint::PaintStyleFacts& style, unsigned sampleFlags = 0);
inline constexpr unsigned kPackedShadowSample = 1u << 5;
bool stagePackedShadowSample(int slot, const double* input, const char16_t* text, unsigned flags);
bool shadowStyleOwns(uint32_t field);
bool shadowStyleValid(const peach_style_entry* entry, size_t count);
void shadowStyleSet(int slot, const peach_style_entry* entry, size_t count);
bool paintsLegacyShadow(int slot, bool dark);
bool surfaceCastsShadow(int slot, bool elevation);

void ensureShadowCapacity(size_t capacity);
void retireShadowSlot(int slot);

}  // namespace peach_style_store

#endif  // PEACH_CORE_STYLE_SHADOW_STYLE_H_
