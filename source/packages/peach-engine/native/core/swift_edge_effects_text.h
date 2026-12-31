#ifndef PEACH_CORE_SWIFT_EDGE_EFFECTS_TEXT_H_
#define PEACH_CORE_SWIFT_EDGE_EFFECTS_TEXT_H_

#include "uikit_commit.h"
#include "../paint/paint_values.h"

#include <cmath>
#include <cstdint>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <unordered_set>
#include <utility>
#include <vector>

namespace peach_uikit {

inline double shaderImageScale = 1;
inline bool shaderImageDark = false;
inline void setShaderImageContext(double scale, bool dark) {
  if (std::isfinite(scale) && scale > 0) shaderImageScale = scale;
  shaderImageDark = dark;
}

std::span<const double> materialTone(uint32_t variant, bool dark);
struct BlurMaterial {
  peach_paint::PaintValue value;
  double sigma;
  bool sampleClipInset;
};
std::optional<BlurMaterial> blurMaterial(double variant, double colorScheme, double amount);

// reserved Field enum slots 70..74 for swift-edge-effects-text
peach_status stageMetalEffect(peach_txn* txn, uint32_t scope, peach_node node,
                              std::span<const uint8_t> payload);
peach_status stageMaterialEffect(peach_txn* txn, uint32_t scope, peach_node node,
                                 std::span<const uint8_t> payload);
peach_status stageUIKitGlassCornerRadius(peach_txn* txn, peach_node node, std::optional<double> radius);
peach_status stageMaskComposition(peach_txn* txn, uint32_t scope, peach_node node,
                                  std::span<const uint8_t> payload);
enum class MaskRole : uint32_t { none, maskedView, maskSlot };
void applyMaskPlacement(peach_node node, MaskRole role, bool viewMask = false,
                        std::optional<bool> swiftUIOpacity = std::nullopt, bool pinsHeader = false,
                        bool pinsUnderBar = false, bool pinsFooter = false, bool pinsAcross = false);
peach_status stageMaskPlacement(peach_txn* txn, peach_node node, MaskRole role,
                                bool swiftUIOpacity = false, bool viewMask = false,
                                bool pinsHeader = false, bool pinsUnderBar = false, bool pinsFooter = false, bool pinsAcross = false);
peach_status stageTextTraits(peach_txn* txn, uint32_t scope, peach_node node,
                             std::span<const uint8_t> payload);
// text a control drew at its own size, which the device text size leaves alone
peach_status stageFixedTextSize(peach_txn* txn, peach_node node);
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

using MeasurementBatches = std::map<std::pair<uint32_t, uint32_t>, std::vector<std::string>>;
void appendMeasurementSample(MeasurementBatches& batches, uint32_t scope, uint32_t root,
                             uint32_t handler, std::span<const double> values);
void dispatchMeasurementBatches(const MeasurementBatches& batches);

bool hasGeometryEffect(peach_node node);
bool geometryEffectChanged(peach_node node);
void collectGeometryEffect(peach_node node, MeasurementBatches& batches);
void deliverGeometryEffectsAfterScroll();
peach_status finishHeldLensPacket(peach_txn* txn);
peach_status releaseHeldLens(peach_txn* txn, peach_node node);
void retireEffectsText(peach_node node);

}  // namespace peach_uikit

#endif
