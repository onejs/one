#ifndef PEACH_COMPOSITE_MATERIAL_FIELDS_H_
#define PEACH_COMPOSITE_MATERIAL_FIELDS_H_
namespace peach_composite {
enum MaterialField : int {
  kMaterialFirst = 24,
  kMaterialFirstRadius = 28,
  kMaterialSecond = 29,
  kMaterialSecondRadius = 33,
  kMaterialGaussian = 34,
  kMaterialBodyOpacity = 35,
  kMaterialMaterialization = 36,
  kMaterialInteraction = 37,
  kMaterialProgress = 38,
  kMaterialCorners = 39,
};
// the variable blur recipe, ending with the capture layer it samples.
enum VariableBlurValue : int {
  kVariableFactor = 0,
  kVariableInsetX = 1,
  kVariableRadius = 2,
  kVariableFillRadius = 3,
  kVariableFill = 4,
  kVariablePlateOpacity = 7,
  kVariablePlateColor = 8,
  kVariableMatrix = 11,
  kVariableMaskValues = 31,
  kVariableGroup = 31 + 384,
  kVariableMaskFill = 32 + 384,
  kVariableValues = 33 + 384,
};
}
#endif
