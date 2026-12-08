#ifndef PEACH_LAYOUT_AUTHORED_LAYOUT_H_
#define PEACH_LAYOUT_AUTHORED_LAYOUT_H_

// validates authored core abi entries before the shared native layout encoder

#include <stdint.h>
#include <unordered_map>
#include "style_record.h"

namespace peach_core_style {

// an entry's unit, as peach_core_closure.h defines it
constexpr uint32_t kUnitNumber = 0;
constexpr uint32_t kUnitPoint = 1;
constexpr uint32_t kUnitPercent = 2;
constexpr uint32_t kUnitAuto = 3;
constexpr uint32_t kUnitUnset = 4;

enum LayoutKey : uint8_t {
#define PEACH_LAYOUT_KEY(name, kind) k_##name,
#include "style_keys.inc"
#undef PEACH_LAYOUT_KEY
  kLayoutKeyCount
};

enum class BoxStyle : uint8_t {
  None, Containment, ReplacedSize, ReplacedRatio, TableLayout, TableBorder, TableSpacing,
  TableCaption, TableSpan, TableHiddenBorders, InitialLetter,
};
BoxStyle boxStyle(uint32_t field);
void applyBoxStyle(int slot, BoxStyle style, uint32_t unit, const double* values);

using Authored = peach_layout_style::Authored;
inline constexpr Authored kDefaultLayout{};

class LayoutPool {
 public:
  // a pooled record and its use count, so more nodes can take it without a lookup
  struct Hold {
    const Authored* style = &kDefaultLayout;
    size_t* uses = nullptr;
  };

  const Authored* replace(const Authored* previous, const Authored& style);
  void release(const Authored* style);
  // takes one use of a pooled record, which the holder later releases
  Hold hold(const Authored* style);
  static const Authored* retain(const Hold& hold) {
    if (hold.uses) ++*hold.uses;
    return hold.style;
  }

 private:
  struct Hash {
    size_t operator()(const Authored& style) const;
  };
  struct Equal {
    bool operator()(const Authored& left, const Authored& right) const;
  };
  std::unordered_map<Authored, size_t, Hash, Equal> rows_;
};

constexpr int kRecordValues = 50;
constexpr int kRecordUnits = 37;
constexpr int kRecordEnums = 15;

void clear(Authored& style);
// the layout key a schema field names, or kLayoutKeyCount for a paint or text field
LayoutKey layoutKey(uint32_t field);
// false when the unit or value is not one this key takes
bool set(Authored& style, LayoutKey key, uint32_t unit, double value);
int cssOverflow(const Authored& style, bool horizontal);
void encode(const Authored& style, float* values, uint8_t* units, uint8_t* enums, uint32_t flags = 0);

}  // namespace peach_core_style

#endif
