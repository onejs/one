#ifndef PEACH_PAINT_GLASS_RESOLVE_H_
#define PEACH_PAINT_GLASS_RESOLVE_H_

#include <array>
#include <optional>
#include <string_view>
#include <string>
#include <vector>

class SkCanvas;
class SkSurface;
class SkImage;
namespace peach_paint { struct PaintValue; }

// a liquid glass config resolved into the glass program's ops and input blocks
// (glass_program.h): its shadows, its contour and either the uikit material
// (op 9) or the refraction shader's uniform block (op 4). the config arrives as
// a record of doubles in PEACH_GLASS_CONFIG_FIELDS order, NaN for an absent field.
namespace peach_glass_resolve {

// a field's text is its path in the config, then "/n" for n numbers, "=a|b"
// for an enum stored as its option's index, "#" for a key stored as the glass
// program key the client assigns it, or "*n:a,b" for a list of up to n objects
// stored as its length and then each item's fields
#define PEACH_GLASS_CONFIG_FIELDS(F)                                                  \
  F(Material, "material=regular|clear|home-dock|home-search|switch-thumb|slider-thumb|" \
              "sidebar|keyboard|sheet", 1)                                            \
  F(Type, "type=regular|clear", 1)                                                    \
  F(ColorScheme, "colorScheme=auto|light|dark", 1)                                    \
  F(Materialization, "materialization", 1)                                            \
  F(MaterialReferenceSize, "materialReferenceSize", 1)                                \
  F(KeyboardIdiom, "keyboardIdiom=phone|pad", 1)                                      \
  F(MaterialStyleCorners, "materialStyleCorners", 1)                                  \
  F(CornerRadius, "cornerRadius", 1)                                                  \
  F(CornerRadii, "cornerRadii/4", 4)                                                  \
  F(ArrowX, "shapeArrow.x", 1)                                                        \
  F(ArrowY, "shapeArrow.y", 1)                                                        \
  F(ArrowDirection, "shapeArrow.direction=up|down|left|right", 1)                     \
  F(ArrowDepth, "shapeArrow.depth", 1)                                                \
  F(ArrowPinned, "shapeArrow.pinned=start|end", 1)                                    \
  F(ArrowCentre, "shapeArrow.centre", 1)                                              \
  F(ArrowEdge, "shapeArrow.edge", 1)                                                  \
  F(InteractionIntensity, "interactionIntensity", 1)                                  \
  F(Interactive, "interactive", 1)                                                    \
  F(TintColor, "tintColor/4", 4)                                                      \
  F(TintColorDark, "tintColorDark/4", 4)                                              \
  F(DarkTintColor, "darkTintColor/4", 4)                                              \
  F(GlassTint, "glassTint/4", 4)                                                      \
  F(GlassBodyTint, "glassBodyTint/4", 4)                                              \
  F(BodyOpacity, "bodyOpacity", 1)                                                    \
  F(InteractionGlow, "interactionGlow.opacity", 1)                                    \
  F(CoveredFlattening, "coveredFlattening", 1)                                        \
  F(MaterialTint, "materialTint.matrix/12", 12)                                       \
  F(MaterialTintOpacity, "materialTint.opacity", 1)                                   \
  F(MaterialTintDark, "materialTintDark.matrix/12", 12)                               \
  F(MaterialTintDarkOpacity, "materialTintDark.opacity", 1)                           \
  F(MergeKey, "merge.key#", 1)                                                        \
  F(MergeSpacing, "merge.spacing", 1)                                                 \
  F(MergeBoundsX, "merge.bounds.x", 1)                                                \
  F(MergeBoundsY, "merge.bounds.y", 1)                                                \
  F(MergeBoundsW, "merge.bounds.width", 1)                                            \
  F(MergeBoundsH, "merge.bounds.height", 1)                                           \
  F(MergeCentreX, "merge.centre.x", 1)                                                \
  F(MergeCentreY, "merge.centre.y", 1)                                                \
  F(FieldRadius, "merge.sampledField.gaussianRadius", 1)                              \
  F(FieldFrom, "merge.sampledField.fromSize", 1)                                      \
  F(FieldTo, "merge.sampledField.toSize", 1)                                          \
  F(FieldProgress, "merge.sampledField.progress", 1)                                  \
  F(MergeMembers, "merge.members*8:x,y,width,height,radius,earlier,folded", 1 + 8 * 7) \
  F(Shadow, "shadow" PEACH_GLASS_SHADOW_FIELDS, 9)                                    \
  F(TallShadow, "tallShadow" PEACH_GLASS_SHADOW_FIELDS, 9)                            \
  F(Contour, "contour*3:opacity,opacityDark,sigma,offsetY,spread/2,afterCapture,"     \
             "stroke,continuous,presented", 1 + 3 * 10)                                \
  F(MeasuredTransfer, "measuredTransfer", 1)                                          \
  F(BodyLift, "bodyLift/2", 2)                                                        \
  F(DarkContextLean, "darkContextLean", 1)                                            \
  F(DetailLift, "detailLift", 1)                                                      \
  F(TallNarrowSigma, "tallNarrowSigma", 1)                                            \
  F(AccessFlatLight, "accessibleBody.reduceTransparency.light/3", 3)                  \
  F(AccessFlatDark, "accessibleBody.reduceTransparency.dark/3", 3)                    \
  F(AccessContrastLight, "accessibleBody.increaseContrast.light/3", 3)                \
  F(AccessContrastDark, "accessibleBody.increaseContrast.dark/3", 3)                  \
  F(TintShadeLight, "tintShade.light/2", 2)                                           \
  F(TintShadeDark, "tintShade.dark/2", 2)                                             \
  F(RingLight, "contourRing.light" PEACH_GLASS_RING_FIELDS, 12)                       \
  F(RingDark, "contourRing.dark" PEACH_GLASS_RING_FIELDS, 12)                         \
  F(RimLight, "rimLighting.light" PEACH_GLASS_RIM_FIELDS, 16)                         \
  F(RimDark, "rimLighting.dark" PEACH_GLASS_RIM_FIELDS, 16)                           \
  F(BodyCurve, "bodyCurve" PEACH_GLASS_CURVE_FIELDS, 21)                              \
  F(BodyCurveDark, "bodyCurveDark" PEACH_GLASS_CURVE_FIELDS, 21)                      \
  F(RefractionAnisotropy, "refractionAnisotropy/2", 2)                                \
  F(RefractionZone, "refractionZone", 1)                                              \
  F(RefractionSharpShare, "refractionSharpShare", 1)                                  \
  F(Thickness, "thickness", 1)                                                        \
  F(LightAngle, "lightAngle", 1)                                                      \
  F(LightIntensity, "lightIntensity", 1)                                              \
  F(AmbientStrength, "ambientStrength", 1)                                            \
  F(LensStrength, "lensStrength", 1)                                                  \
  F(EdgeAmbient, "edgeAmbient", 1)                                                    \
  F(RefractVariant, "refractVariant=soft|lens|ends", 1)                               \
  F(Vibrancy, "vibrancy", 1)                                                          \
  F(VibrancyDark, "vibrancyDark", 1)                                                  \
  F(VibrancyLuma, "vibrancyLuma=rec601|rec709", 1)                                    \
  F(CapturePadding, "capturePadding", 1)                                              \
  F(BlurSigma, "blurSigma", 1)                                                        \
  F(WideBlurSigma, "wideBlurSigma", 1)                                                \
  F(ChromaticAberration, "chromaticAberration", 1)                                    \
  F(RefractionInset, "refractionInset", 1)                                            \
  F(RefractionExponent, "refractionExponent", 1)                                      \
  F(Magnification, "magnification", 1)                                                \
  F(LiftOutside, "bodyLiftOutside.lift/2", 2)                                         \
  F(LiftOutsideChroma, "bodyLiftOutside.chroma/2", 2)                                 \
  F(LiftOutsideRect, "bodyLiftOutside.x;bodyLiftOutside.y;bodyLiftOutside.width;"     \
                     "bodyLiftOutside.height;bodyLiftOutside.radius;"                 \
                     "bodyLiftOutside.scaleX;bodyLiftOutside.scaleY", 7)              \
  F(RimWidth, "rimWidth", 1)                                                          \
  F(ContinuousCorners, "continuousCorners", 1)                                        \
  F(RefractionSampleOffset, "refractionSampleOffset/2", 2)                            \
  F(LensOptics, "lensOptics.refractionDisplacement;lensOptics.reflectionDisplacementX;" \
                "lensOptics.reflectionEdgeEnd;lensOptics.reflectionSharpness;"        \
                "lensOptics.reflectionPersistence;lensOptics.reflectionDirection;"    \
                "lensOptics.reflectionOpacity", 7)                                    \
  F(RimFold, "rimFold/3", 3)                                                          \
  F(SoftFold, "softFold/2", 2)                                                        \
  F(FoldLimit, "foldLimit/2", 2)                                                      \
  F(ProbeKey, "sharedMaterialProbe.key#", 1)                                          \
  F(Probe, "sharedMaterialProbe.offsetX;sharedMaterialProbe.offsetY;"                 \
           "sharedMaterialProbe.width;sharedMaterialProbe.height;"                    \
           "sharedMaterialProbe.absolute", 5)                                         \
  F(AdaptiveForeground, "adaptiveForeground.lightMaterial.baseLevel;"                 \
                        "adaptiveForeground.lightMaterial.levelLumaSlope;"            \
                        "adaptiveForeground.lightMaterial.chromaGain;"                \
                        "adaptiveForeground.darkMaterial.baseLevel;"                  \
                        "adaptiveForeground.darkMaterial.levelLumaSlope;"             \
                        "adaptiveForeground.darkMaterial.chromaGain", 6)              \
  F(OuterRim, "outerRim.width;outerRim.wallOpacity/2;outerRim.endOpacity/2", 5)       \
  F(StaticBackdrop, "staticBackdrop", 1)

// a shadow, contour ring, rim lighting and body curve, each a run of fields
// under its parent's path
#define PEACH_GLASS_SHADOW_FIELDS                                                     \
  "{opacity;opacityDark;sigma;offsetY;spread/2;afterCapture;stroke;continuous}"
#define PEACH_GLASS_RING_FIELDS                                                       \
  "{end/2;wall/2;slope;knee/2;highlight.height;highlight.angle;highlight.spread;"     \
  "highlight.bias;highlight.softness}"
#define PEACH_GLASS_RIM_FIELDS                                                        \
  "{ambient;key;kick;tail;lobe;endShare;endReach/2;topReach/4;lobeBody;baseSlope;"    \
  "baseChannels;chromaLift}"
#define PEACH_GLASS_CURVE_FIELDS                                                      \
  "{level/4;chromaGain;rim.base;rim.perLuma;rim.perLevel;rim.falloff;"                \
  "rim.horizontalOnly;rim.perBody;rim.centre/2;rim.linear;rim.tail/2;rim.soft;"       \
  "rim.wrap/4}"

enum class Field : int {
#define PEACH_GLASS_FIELD_ID(id, text, width) id,
  PEACH_GLASS_CONFIG_FIELDS(PEACH_GLASS_FIELD_ID)
#undef PEACH_GLASS_FIELD_ID
  kCount
};

constexpr int kFieldWidths[] = {
#define PEACH_GLASS_FIELD_WIDTH(id, text, width) width,
    PEACH_GLASS_CONFIG_FIELDS(PEACH_GLASS_FIELD_WIDTH)
#undef PEACH_GLASS_FIELD_WIDTH
};

constexpr int fieldOffset(Field field) {
  int offset = 0;
  for (int i = 0; i < static_cast<int>(field); ++i) offset += kFieldWidths[i];
  return offset;
}
constexpr int kRecordLength = fieldOffset(Field::kCount);

// what the client knows of the draw beside its config
struct Environment {
  double x = 0, y = 0, w = 0, h = 0;
  bool dark = false;
  // glass-material.ts glassMaterialDraws
  bool drawsMaterial = false;
  double tintAmount = 0.5;
  bool reduceTransparency = false;
  bool increaseContrast = false;
  // the surface's glass id and the tenant snapshot it samples, or a 0 image
  double surface = 0, tenantImage = 0, tenantScale = 1;
  double motionSlot = -1;
  // the program key of the backdrop cache key, whether that key was a number,
  // and whether there was one
  double backdropKey = 0;
  bool backdropNumbered = false, backdropKeyed = false;
  bool layered = false;
  // the refraction effects, by variant, and the adaptive foreground effect
  double softEffect = 0, lensEffect = 0, endsEffect = 0, adaptiveEffect = 0;
};

// where the resolution writes: the program's input block and its op and
// tenant calls (glass_program.h GlassPrograms)
class Sink {
 public:
  virtual ~Sink() = default;
  virtual double* input() = 0;
  virtual void op(int kind, double x, double y, double w, double h) = 0;
  virtual void tenant(double surface, double image, double scale) = 0;
};

struct ConfigField {
  enum Kind { kNumber, kEnum, kKey, kList } kind = kNumber;
  std::vector<std::string> path, options;
  int width = 1, max = 0;
  std::vector<ConfigField> items;
};
const std::vector<ConfigField>& configFields();

constexpr int kInputLength = 576;
constexpr int kResolvedMaterial = 1;
constexpr int kResolvedRefraction = 2;
constexpr int kMissingEffects = -1;
constexpr int kSidebarAppearance = -2;
int resolve(const double* record, const Environment& env, Sink& sink);
void writeContextMenu(double radius, bool dark, double* record);
void writePreset(int code, double radius, double intensity, int mode, double* record);
// a React _liquidGlass preset by its native table name; nullopt for an unknown name
std::optional<peach_paint::PaintValue> presetGlass(std::string_view name, double radius,
    double intensity, int mode, const std::array<double, 4>* tint,
    bool adaptiveForeground = false, double bodyOpacityScale = 1.0);
peach_paint::PaintValue writeGlassEffect(bool clear, int scheme, double radius,
    double bodyScale, double padding, double intensity, bool interactive,
    const std::array<double, 4>* bodyTint, double* record);
void writeToolbarButton(double radius, double* record, peach_paint::PaintValue* paintOut = nullptr,
                        int colorScheme = 0);
void writeSheet(double* record);
void writeRegularGlass(double radius, double* record, peach_paint::PaintValue* paintOut = nullptr);
void writeActionSheet(double radius, double* record,
                      peach_paint::PaintValue* paintOut = nullptr);
void writeToolbarCapsule(double radius, bool prominent, const double* tint, double* record,
                         peach_paint::PaintValue* paintOut = nullptr, int colorScheme = 0, bool enabled = true);
peach_paint::PaintValue writeButtonGlass(double radius, bool prominent, bool enabled, bool uiKit,
    int scheme, double bodyScale, const std::array<double, 4>* tint, double* record);
void writeSidebar(double radius, double* record);
void drawToolbarOverlay(SkCanvas*, SkSurface*, double surfaceId, double dpr, double now,
                        double x, double y, double w, double h, double radius,
                        bool dark, bool reduceTransparency, bool increaseContrast, double tintAmount,
                        SkImage* tenant, double tenantScale);
// the clear lens of the text magnifier, bending the edge of what `surface` already shows
// by `bend`, 0 to 1
void drawMagnifierLens(SkCanvas*, SkSurface*, double dpr, double now, double w, double h,
                       double radius, double bend);

// the shapes a glass bridges with (glass-paint.ts LiquidGlassMerge), written to
// out as bounds x y w h, centre x y, then per member x y w h radius earlier role.
constexpr int kMergeMembers = 8;
constexpr int kMergeOutLength = 6 + kMergeMembers * 7;
constexpr int kNoMerge = -1;
constexpr int kMergeCrowded = -2;
struct Surface {
  std::array<double, 5> rect;
  int material;
  std::array<double, 4> tint;
};
// a container member's merge: the count written, kNoMerge, or kMergeCrowded
// with out[0] holding how many surfaces were in reach
int memberMerge(const std::vector<Surface>& members, int index, double spacing, double* out);
// the surface rect (x y w h) and its folded rects form
int foldedMerge(const double* rect, const double* folded, int count, double outset,
                double* out);

}  // namespace peach_glass_resolve

#endif
