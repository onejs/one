#pragma once
#include "leaf_record.h"
#include <array>

namespace peach_text_record {
constexpr size_t kLanes = 69;
constexpr size_t kHeaderBytes = 40 + kLanes * sizeof(double);
constexpr size_t kSelection = 14;
constexpr size_t kNumeric = 47;
constexpr size_t kSelectionLanes = kNumeric - kSelection;
constexpr size_t kAttributed = 55;
constexpr size_t kResolvedGeometry = 56;
constexpr size_t kPlaced = 61;
enum Part { program, overlay, decorations, ellipsize, numericText, numericKey, embeds, underlay, lineShifts, kParts };
struct View : peach_leaf_record::View {
    const double* lanes() const { return reinterpret_cast<const double*>(bytes + 40); }
    const uint8_t* part(Part part) const;
    size_t size(Part part) const;
};
size_t measure(const uint8_t* bytes, size_t length);
// answers whether the stored paint record changed.
bool adopt(int slot, const uint8_t* bytes, size_t length);
void place(int slot, const double* lanes, const std::array<std::vector<uint8_t>, kParts>& parts);
void clear(int slot);
View read(int slot);
}
