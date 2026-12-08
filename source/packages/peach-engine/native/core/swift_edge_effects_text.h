#ifndef PEACH_CORE_SWIFT_EDGE_EFFECTS_TEXT_H_
#define PEACH_CORE_SWIFT_EDGE_EFFECTS_TEXT_H_

#include "uikit_commit.h"
#include "../paint/paint_values.h"

#include <cmath>
#include <cstdint>
#include <optional>
#include <span>
#include <unordered_set>
#include <utility>

namespace peach_uikit {

inline double shaderImageScale = 1;
inline bool shaderImageDark = false;
inline void setShaderImageContext(double scale, bool dark) {
  if (std::isfinite(scale) && scale > 0) shaderImageScale = scale;
  shaderImageDark = dark;
}

// reserved Field enum slots 70..74 for swift-edge-effects-text
peach_status stageMetalEffect(peach_txn* txn, uint32_t scope, peach_node node,
                              std::span<const uint8_t> payload);
peach_status stageMaterialEffect(peach_txn* txn, uint32_t scope, peach_node node,
                                 std::span<const uint8_t> payload);
peach_status stageUIKitGlassCornerRadius(peach_txn* txn, peach_node node, std::optional<double> radius);
peach_status stageMaskComposition(peach_txn* txn, uint32_t scope, peach_node node,
                                  std::span<const uint8_t> payload);
enum class MaskRole : uint32_t { none, maskedView, maskSlot };
peach_status stageMaskPlacement(peach_txn* txn, peach_node node, MaskRole role,
                                bool viewMask = false, bool swiftUIOpacity = false);
peach_status stageTextTraits(peach_txn* txn, uint32_t scope, peach_node node,
                             std::span<const uint8_t> payload);
peach_status stageGeometryEffect(peach_txn* txn, uint32_t scope, peach_node node,
                                 std::span<const uint8_t> payload,
                                 const std::unordered_set<uint64_t>& released);

// shared transactional paint-fact overlay owned jointly by Field 2 (stageGuestStyle)
// and Fields 71..73 (material, mask, textTraits)
peach_status stageGuestStylePaintFacts(
    peach_txn* txn, peach_node node,
    std::span<const std::pair<uint32_t, std::optional<peach_paint::PaintValue>>> updates);

void commitEffectsText();
void abandonEffectsText();
void resetEffectsText();

bool hasGeometryEffect(peach_node node);
bool geometryEffectChanged(peach_node node);
void deliverGeometryEffect(peach_node node);
void deliverGeometryEffectsAfterScroll();
peach_status finishHeldLensPacket(peach_txn* txn);
peach_status releaseHeldLens(peach_txn* txn, peach_node node);
void retireEffectsText(peach_node node);

}  // namespace peach_uikit

#endif
