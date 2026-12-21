#include "outline_style.h"
#include "paint_style.h"
#include "peach_core_closure_fields.h"
#include "../../native/scene_table.h"
#include "../../native/core/style/slot_records.h"

#include <cmath>
#include <vector>

using namespace peach_core_impl;
using namespace peach_scene;

struct peach_core_impl::OutlineStyles {
  peach_style_store::SlotRecords<OutlineRecord> records;
};

namespace {

OutlineRecord& recordAt(OutlineStyles* styles, peach_core* core, int slot) {
  auto& records = styles->records;
  if (static_cast<size_t>(slot) >= records.size()) records.resize(static_cast<size_t>(capacity(core)));
  return records.write(static_cast<size_t>(slot));
}

uint32_t strokeCode(uint32_t ordinal) {
  if (ordinal == PEACH_ENUM_outlineStyle_dashed) return 1;
  if (ordinal == PEACH_ENUM_outlineStyle_dotted) return 2;
  if (ordinal == PEACH_ENUM_outlineStyle_double) return 3;
  return 0;
}

}  // namespace

OutlineStyles* peach_core_impl::outlineStylesCreate() { return new OutlineStyles; }
void peach_core_impl::outlineStylesDestroy(OutlineStyles* styles) { delete styles; }

bool peach_core_impl::outlineStyleOwns(const peach_closure_style_entry& entry) {
  switch (entry.field) {
    case PEACH_FIELD_outlineWidth:
    case PEACH_FIELD_outlineColor:
    case PEACH_FIELD_outlineOffset:
    case PEACH_FIELD_outlineStyle:
      return true;
    default:
      return false;
  }
}

bool peach_core_impl::outlineStyleValid(const peach_closure_style_entry& entry) {
  if (entry.unit == peach_core_style::kUnitUnset) return true;
  switch (entry.field) {
    case PEACH_FIELD_outlineColor:
      return validColor(entry);
    case PEACH_FIELD_outlineWidth:
    case PEACH_FIELD_outlineOffset:
      return entry.unit == peach_core_style::kUnitNumber && std::isfinite(entry.value[0]);
    case PEACH_FIELD_outlineStyle:
      return entry.unit == peach_core_style::kUnitNumber &&
             entry.value[0] >= 0 && entry.value[0] < PEACH_ENUM_outlineStyle_COUNT &&
             std::floor(entry.value[0]) == entry.value[0];
    default:
      return false;
  }
}

bool peach_core_impl::outlineStyle(OutlineStyles* styles, peach_core* core, int slot,
    const peach_closure_style_entry& entry) {
  OutlineRecord& r = recordAt(styles, core, slot);
  const OutlineRecord defaults;
  const bool unset = entry.unit == peach_core_style::kUnitUnset;
  switch (entry.field) {
    case PEACH_FIELD_outlineWidth:
      r.width = unset ? defaults.width : (entry.value[0] > 0 ? entry.value[0] : 0);
      break;
    case PEACH_FIELD_outlineColor:
      for (int i = 0; i < 4; i++)
        r.color[i] = unset ? defaults.color[i] : static_cast<float>(entry.value[i]);
      break;
    case PEACH_FIELD_outlineOffset:
      r.offset = unset ? defaults.offset : entry.value[0];
      break;
    case PEACH_FIELD_outlineStyle:
      r.style = unset ? defaults.style : strokeCode(static_cast<uint32_t>(entry.value[0]));
      break;
    default:
      return false;
  }

  int32_t& bits = core->table->integers(slot)[kPaintBits];
  if (r.width > 0 && r.color[3] > 0.001f) {
    bits |= kPaintOutline;
  } else {
    bits &= ~kPaintOutline;
  }
  paintStyleFill(core, slot);
  return true;
}

const OutlineRecord& peach_core_impl::outlineStyleRecord(OutlineStyles* styles, peach_core*, int slot) {
  static const OutlineRecord kDefault{};
  if (!styles || slot < 0) return kDefault;
  return styles->records.read(static_cast<size_t>(slot));
}

void peach_core_impl::outlineStyleRetire(OutlineStyles* styles, int slot) {
  if (styles && slot >= 0) styles->records.reset(static_cast<size_t>(slot));
}
