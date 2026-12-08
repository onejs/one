#pragma once

#include <array>
#include <cstdint>
#include <limits>
#include <span>
#include <vector>

namespace peach_core_scene {
enum RecordColumn {
#define PEACH_NODE_COLUMN(symbol, index, client, kind, storage, shift, effect) symbol = index,
#include "node_record_schema.inc"
#undef PEACH_NODE_COLUMN
  kRecordColumns,
  kDenseRecordColumns = kSharedLayoutSlot + 1,
};

enum class RecordType {
  number, negative, unknownNumber, optionalNumber, nullableNumber, boolean,
  nullableBoolean, optionalBoolean, optionalNullableBoolean, inheritedBoolean,
  colorScheme, renderer, epsilon, nullableString, optionalString,
};
enum class RecordStorage { dense, sparse, packed, text };
enum class RecordEffect : uint16_t {
  none = 0, inlineRole = 1, selection = 2, refresh = 4, promoted = 8,
  paintInputs = 16, hidden = 32, clipped = 64,
};

struct RecordColumnSpec {
  RecordType type;
  RecordStorage storage;
  unsigned shift;
  RecordEffect effect;

  constexpr double defaultValue() const {
    switch (type) {
      case RecordType::negative: return -1;
      case RecordType::nullableNumber:
      case RecordType::nullableBoolean:
      case RecordType::optionalNumber:
      case RecordType::optionalBoolean:
      case RecordType::optionalNullableBoolean:
      case RecordType::unknownNumber:
      case RecordType::inheritedBoolean:
        return std::numeric_limits<double>::quiet_NaN();
      default: return 0;
    }
  }
  constexpr bool packsPresence() const {
    return type == RecordType::optionalBoolean || type == RecordType::optionalNullableBoolean;
  }
  constexpr unsigned packedMask() const {
    return packsPresence() || type == RecordType::colorScheme || type == RecordType::epsilon ? 3 : 1;
  }
};

inline constexpr RecordColumnSpec recordColumns[] = {
#define PEACH_NODE_COLUMN(symbol, index, client, kind, storage, shift, effect) \
  {RecordType::kind, RecordStorage::storage, shift, RecordEffect::effect},
#include "node_record_schema.inc"
#undef PEACH_NODE_COLUMN
};
static_assert(sizeof(recordColumns) / sizeof(*recordColumns) == kRecordColumns);
inline constexpr auto denseRecordDefaults = [] {
  std::array<double, kDenseRecordColumns> defaults{};
  for (int column = 0; column < kDenseRecordColumns; ++column)
    defaults[column] = recordColumns[column].defaultValue();
  return defaults;
}();

enum RecordQuery {
  kScrollContentMaxRight = 256, kScrollContentMaxBottom, kScrollContentWidth, kScrollContentHeight,
  kScrollChildWidth, kScrollChildHeight
};

const double* sceneRecordValues(int slot);
void writeVisibilityScan(uint64_t node, double revision, double keysRevision, bool candidate);
// whether a scene packet created the slot, so no authoring realm paints it
bool sceneImported(int slot);
// whether an imported surface is being republished or recorded out of this realm
bool sceneRepublishing();
// whether its author painted an imported slot and sent what it painted. the walk
// replays that; a slot whose author never painted is prepared here as a local one is
bool sceneReplayed(int slot);
bool sceneReplaysText(int slot);
bool sceneController(int slot);
bool hasAnyControllerGlass();
bool hasAnyControllerGlow();
std::span<const double> controllerGlass(int slot);
// the inline attachments a text's paragraph placed, in placeholder order: set
// takes their slots, and read gives the live ones' slots and tags
void setSceneInlineEmbeds(int slot, const int32_t* embeds, int count);
void sceneInlineEmbeds(int slot, std::vector<int>& slots, std::vector<int32_t>* tags = nullptr);
}
