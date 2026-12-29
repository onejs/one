#ifndef PEACH_CORE_STYLE_STORE_H_
#define PEACH_CORE_STYLE_STORE_H_

#include <stddef.h>
#include <stdint.h>

#include <array>
#include <memory>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace peach_core_scene { struct SnapshotWriter; struct SnapshotReader; }
struct peach_style_entry;

namespace peach_style_store {

struct BorderRecord;
struct LayoutRecord;
struct TextRecord;
struct VisualRecord;

class StylePatch {
 public:
  StylePatch() = default;
  ~StylePatch();
  StylePatch(const StylePatch&) = delete;
  StylePatch& operator=(const StylePatch&) = delete;

  void apply(int slot, const peach_style_entry* entries, size_t count);

 private:
  bool bind(int slot, uint32_t before) const;
  void remember(int slot, uint32_t before);

  using Setter = void (*)(int, const peach_style_entry*, size_t);
  struct SlotWrite { size_t offset, count; Setter set; };
  std::vector<SlotWrite> writes_;
  std::unordered_map<uint32_t, uint32_t> results_;

  static void applyEntries(int, const peach_style_entry*, size_t, StylePatch*);
  friend void applyStyleEntries(int, const peach_style_entry*, size_t);
};

struct DerivedStyleRecords {
  std::shared_ptr<BorderRecord> border;
  std::shared_ptr<LayoutRecord> layout;
  std::shared_ptr<TextRecord> text;
  std::shared_ptr<VisualRecord> visual;
};

// only a newly authored style needs its derived records updated.
DerivedStyleRecords* retainStyleEntries(int slot, const peach_style_entry* entries, size_t count,
                                        bool* skipSlotEffects = nullptr);
void markAuthoredSlotEffects(int slot);
const DerivedStyleRecords* authoredDerivedStyles(int slot);
void settleStyleEntries();

template <typename Record>
const Record& readDerivedStyle(int slot, std::shared_ptr<Record> DerivedStyleRecords::*member) {
  static const Record empty{};
  const auto* styles = authoredDerivedStyles(slot);
  return styles && (styles->*member) ? *(styles->*member) : empty;
}

template <typename Record>
Record& writeDerivedStyle(std::shared_ptr<Record>& record) {
  if (!record) record = std::make_shared<Record>();
  else if (record.use_count() != 1) record = std::make_shared<Record>(*record);
  return *record;
}

void snapshotAuthored(peach_core_scene::SnapshotWriter& out);
void restoreAuthored(peach_core_scene::SnapshotReader& in);

constexpr size_t kStyleBufferLength = 128;
constexpr size_t kStyleTextCapacity = 8192;

struct DamageOutsets {
  double left = 0, top = 0, right = 0, bottom = 0;
  void expand(double l, double t, double r, double b);
  void blur(double x, double y, double radius);
};

// the reach each family adds past a box, for the paint walk
void shadowDamageOutsets(int slot, DamageOutsets& outsets);
void textDamageOutsets(int slot, bool numericText, DamageOutsets& outsets);
// the slot's own fontSize, 14 without one
double textFontSize(int slot);
// whether textShadowRadius is nonzero or a textShadowOffset is set
bool textShadowSet(int slot);
void visualDamageOutsets(int slot, DamageOutsets& outsets);
double visualOutlineWidth(int slot);
int visualBlendMode(int slot);
bool visualHasBlendMode(int slot);
enum VisualIsolation { kNoIsolation, kIsolate, kIsolateLinear, kIsolateExtendedLinear };
VisualIsolation visualIsolation(int slot);

// the css outline drawOutline strokes: its width (0 without one), offset,
// stroke style code and color in the scheme, the view's color without its own
struct OutlineStroke {
  double width = 0, offset = 0;
  int style = 0;
  float color[4] = {};
};
OutlineStroke visualOutline(int slot, bool dark);

// whether the transform is potentially active: authored with at least one entry
bool transformActive(int slot);
bool transformTextActive(std::string_view text);
bool transformHasNonTranslate(int slot);
// the sum of the finite numeric translations
void transformFiniteTranslate(int slot, double& x, double& y);
// whether an authored op can take the layer out of its plane
bool transformMayLeavePlane(int slot);
bool transformSamplesTextBacking(int slot, bool swift);

// the legacy shadow's reach: whether it casts (shadowOpacity above zero and a
// color that shows in either scheme), its sigma and offset in points; whether
// a box shadow is set; the elevation, 0 without one
struct ShadowReach {
  bool legacy = false;
  double sigma = 0, offsetX = 0, offsetY = 0;
  bool boxShadow = false;
  double elevation = 0;
};
ShadowReach shadowReach(int slot);
// whether shadowOpacity, shadowRadius or a box shadow is set, which a style
// record counts as a paint escape whatever the values
bool shadowAuthored(int slot);
bool shadowColorMayBeVisible(int slot);

// a css box shadow, its color as javascript's reader hands it on through an
// rgba string: channels in 255ths, a numeric alpha to six places, black
// without a color
struct BoxShadow {
  double offsetX = 0, offsetY = 0, blurRadius = 0, spread = 0;
  bool inset = false;
  float color[4] = {0, 0, 0, 1};
  bool operator==(const BoxShadow&) const = default;
};
size_t boxShadowCount(int slot);
BoxShadow boxShadow(int slot, size_t index, bool dark);

// the shadow* props: shadowOpacity when set, the shadow color in the scheme
// (black without one), the offset and whether each axis is set (x 0 and y -3
// without an offset) and shadowRadius
struct LegacyShadow {
  bool hasOpacity = false;
  double opacity = 0;
  bool hasColor = false;
  float color[4] = {0, 0, 0, 1};
  bool hasOffsetWidth = false, hasOffsetHeight = false;
  double offsetX = 0, offsetY = -3, radius = 3;
};
LegacyShadow legacyShadow(int slot, bool dark);

// the _coreAnimationShadowPath state (0 unset, 1 null, 2 a path) and the
// path's x, y, width and height
int borderShadowPath(int slot, double rect[5]);
bool borderHasShadowPath(int slot);
// whether core animation casts the shadow from a shadowPath: the one set, or
// the one react native sets for an opaque background
bool shadowCastsFromPath(int slot, bool dark);
// a part's continuous-corner shape, -1 plain; part 0 fill, 1 border, 2 clip,
// 3 shadow, 4 box shadow
double borderSquircleShape(int slot, int part, const double radii[4], double w, double h,
                           bool dark);
bool borderSquircle(int slot);
bool borderCurveContinuous(int slot);
bool borderContinuousCorners(int slot);
std::array<double, 4> borderCornerRadii(int slot);
// a box's resolved corner radii (tl, tr, br, bl), side widths and paint colors
// (top, right, bottom, left) in the scheme, its background color in the
// scheme (transparent without one), its stroke style code, whether its sides
// share a color and its own top color's alpha byte (0 without one)
struct BorderBox {
  double radii[4] = {};
  double widths[4] = {};
  float colors[4][4] = {};
  float fill[4] = {};
  int strokeCode = 0;
  bool uniformColor = true;
  bool hasFill = false;
  int topRawAlpha = 0;
};
BorderBox borderBox(int slot, bool dark);
bool borderHasFill(int slot);
const float* authoredBorderColor(int slot, bool dark);
const float* authoredBackgroundColor(int slot, bool dark);
bool borderFillVisible(int slot);
// whether core animation draws the border itself rather than a border image
bool borderCoreAnimationDraws(int slot, bool clips, const double radii[4], double w, double h,
                              bool dark);
// flags: 1 clips, 2 allows a legacy shadow, 4 a backdrop blur, 8 legacy and 16
// elevation shadows cast, 32 dark, 64 its filter draws nothing of the box
bool boxPaintsAtMostFill(int borderSlot, int visualSlot, int shadowSlot, int effectSlot,
                        int backdropSlot, int flags);

// a box's first background layer as javascript's reader hands it on: its type
// (0 linear, 1 radial, 2 sweep, 3 mesh) and whether its stops interpolate
// unpremultiplied; a linear's end point fractions, css angle when set, corner
// code (0 none, then tl, tr, br, bl) and center when set; a radial or sweep's
// center lengths (unit 1 a fraction of the side, 0 points), a radial's shape
// (0 circle), explicit radii when set or size keyword (0 none, then closest
// side, closest corner, farthest side, farthest corner) and a sweep's
// unitAngles; then each resolved stop's rgba through an rgba string (channels
// in 255ths and alpha to four places) and its location
struct GradientPaint {
  int type = 0;
  bool unpremultiplied = false;
  bool genericRGB = false;
  double startX = 0, startY = 0, endX = 0, endY = 0;
  bool hasCssAngle = false;
  double cssAngle = 0;
  int cssCorner = 0;
  bool hasCenter = false;
  double centerX = 0.5, centerY = 0.5;
  double cx = 0.5, cy = 0.5;
  int cxUnit = 1, cyUnit = 1;
  int shape = 1;
  bool hasRadii = false;
  double rx = 0, ry = 0;
  int rxUnit = 1, ryUnit = 1;
  int sizeKeyword = 0;
  bool unitAngles = false;
  std::array<float, 4> bounds{};
  bool symbolBounds = false, parentBounds = false;
  int meshRows = 0, meshColumns = 0;
  bool meshSmoothsColors = true, meshHasBackground = false, meshPerceptual = false;
  float meshBackground[4] = {};
  std::vector<double> meshPoints;
  std::vector<float> rgba;
  std::vector<double> locations;
};
GradientPaint gradientPaint(int slot, bool dark, size_t layer = 0);

double* inputBuffer();
double* outputBuffer();
char* textInputBuffer();

void ensureCapacity(size_t capacity);
// binds an already-interned style id onto an unstyled slot; when hasSlotEffects is null,
// rejects styles with slot side effects, otherwise reports whether the caller must replay them
bool useCachedStyleId(int slot, uint32_t id, bool* hasSlotEffects = nullptr);
enum StyleRecordFamilyBit : uint8_t {
  kStyleFamilyBackdrop = 1u << 0,
  kStyleFamilyGradient = 1u << 1,
  kStyleFamilyTransform = 1u << 2,
  kStyleFamilyShadow = 1u << 3,
  kStyleFamilyEffect = 1u << 4,
  kStyleFamilyPresentedBorder = 1u << 5,
};
void markStyleRecordSlot(int slot, uint8_t bit);
void unmarkStyleRecordSlot(int slot, uint8_t bit);
uint8_t slotStyleFamilyMask(int slot);
// clears the authored style and its family records; the node keeps its paint facts
void resetAuthored(int slot);
void retireStyleRecords(int slot);
void retireStyleBatch(bool begin);

}  // namespace peach_style_store

#endif
