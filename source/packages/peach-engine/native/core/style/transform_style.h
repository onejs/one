#ifndef PEACH_CORE_STYLE_TRANSFORM_STYLE_H_
#define PEACH_CORE_STYLE_TRANSFORM_STYLE_H_

#include <stddef.h>
#include <stdint.h>
#include <array>
#include <optional>
#include <span>
#include <string_view>
#include <utility>
#include <vector>

struct peach_style_entry;
namespace peach_paint { struct PaintStyleFacts; }

namespace peach_style_store {

bool transformNeedsFrameObserver(int slot, bool live);
bool transformUsesNativeInput(int slot);


enum TransformKeyKind {
  kTKeyEmpty = 0,
  kTKeyTranslateX = 1,
  kTKeyTranslateY = 2,
  kTKeyScale = 3,
  kTKeyScaleX = 4,
  kTKeyScaleY = 5,
  kTKeyPerspective = 6,
  kTKeyRotateX = 7,
  kTKeyRotateY = 8,
  kTKeyRotate = 9,
  kTKeyRotateZ = 10,
  kTKeySkewX = 11,
  kTKeySkewY = 12,
  kTKeyMatrix = 13,
  kTKeyUnknown = 14,
  kTKeyNonObject = 15,
  kTKeyTranslatePair = 16,
};

enum TransformValKind {
  kTValInvalid = 0,
  kTValNumber = 1,
  kTValString = 2,
  kTValMatrixValid = 3,
  kTValMatrixInvalid = 4,
  kTValObjectInner = 5,
};

enum TransformReadOut {
  kTReadAuthoredLength = 0,
  kTReadHasActive = 1,
  kTReadHasNonTranslate = 2,
  kTReadListBounded = 3,
  kTReadSceneUnbounded = 4,
  kTReadSceneOpCount = 5,
  kTReadSceneTx = 6,
  kTReadSceneTy = 7,
  kTReadHasOrigin = 8,
  kTReadKeyOpCount = 9,
  kTReadHasNonTranslateEntry = 10,
};

enum TransformResolveOut {
  kTResValid = 0,
  kTResMatrix = 1,
  kTResDeterminant = 10,
  kTResPlanar = 11,
  kTResFacesAway = 12,
  kTResHasPercentTranslate = 13,
  kTResPercentTx = 14,
  kTResPercentTy = 15,
};

// transform and transformOrigin: unset, a css string, or a list. a transform
// list's value[1] counts its authored objects, and each item carries its value,
// then its object's index, its key's TransformKeyKind and how the raw value
// was written; an origin list holds x, y and z
// a translate-pair marker carries its authored length, followed by x and y
// values; the native owner validates and expands it into two authored entries
constexpr unsigned kTransformSampleDynamic = 1u;
constexpr unsigned kTransformSampleNoCache = 2u;
constexpr unsigned kTransformSampleNative = 4u;
constexpr unsigned kTransformSampleWire = 8u;

bool stageTransformStyle(int slot, const peach_paint::PaintStyleFacts& style, unsigned sampleFlags = 0);
bool transformStyleOwns(uint32_t field);
bool transformStyleValid(const peach_style_entry* entry, size_t count);
void transformStyleSet(int slot, const peach_style_entry* entry, size_t count);
void setOneTransform(int slot, const peach_style_entry* entries, size_t count);
void setOneTransformOrigin(int slot, const peach_style_entry& entry);
// the transform One composed for a slot, as the scene record a receiving realm adopts
std::vector<peach_style_entry> oneTransformRecord(int slot);
// the slot's own transform, without the animation a presentation shows over it
std::vector<peach_style_entry> authoredOneTransformRecord(int slot);
bool hasAnyOneTransform();
void adoptOneTransformRecord(int slot, const peach_style_entry* entries, size_t count);
// an animation's transform entries drawn over the slot's own, which restoreOneTransform puts back
void presentOneTransform(int slot, std::span<const peach_style_entry> over);
void restoreOneTransform(int slot);
bool oneTransformRecordValid(const peach_style_entry* entries, size_t count);
void setResolvedTransform(int slot, const double* matrix);

constexpr size_t kTransformOpWords = 22;
bool readNormalizedTransformOp(int slot, size_t index, double* out);
std::span<const double> normalizedTransformRecord(int slot);
uintptr_t normalizedTransformEntries(int slot);
bool transformGeometrySizes(int slot);
void transformResolvedOrigin(int slot, double width, double height, double out[3]);
bool transformZeroAngle(uint32_t field, double value);
bool transformZeroAngle(uint32_t field, std::string_view value);

void ensureTransformCapacity(size_t capacity);
void retireTransformSlot(int slot);
bool hasTransformStyleState(int slot);
void resolveTransform(int slot, double x, double y, double width, double height, double* out);
void setFlexTransform(int slot, const std::array<double, 4>& pose);
bool hasAnyFlexTransform();
std::optional<std::array<double, 4>> flexTransform(int slot);
void resolveNodeTransform(int slot, int styleSlot, double x, double y,
                          double width, double height, double* out);
std::vector<std::pair<const char*, double>> numericTransformEntries(int slot);
double scrollAxisScale(int slot, bool horizontal, double scale);

}  // namespace peach_style_store

#endif
