// the closure's painter: SkParagraph text in the supplied faces, images the
// host decoded, a raster target and the native paint walk, or Graphite on the
// host's Dawn device once gpu-v1 attaches one
#include "../../native/frame/surface_render.h"
#include "../../native/pointer_lane.h"
#include "../../native/paint/paint_facts.h"
#include "../../native/paint/border_image.h"
#include "../../native/paint/css_clip.h"
#include "../../native/paint/css_font_data.h"
#include "../../native/paint/css_view_transition.h"
#include "../../native/paint/css_backdrop.h"
#if defined(__APPLE__)
#include "../paint/mask_images.h"
#endif
#include "../../native/paint/filter_ops.h"
#include "../../native/paint/retained_state.h"
#include "../../native/paint/surface_frame.h"
#include "../../native/paint/walk_inputs.h"
#include "../../native/paint/walk_order.h"
#include "../../native/core/style/gradient_style.h"
#include "../../native/core/style/style_store.h"
#include "../../native/core/style/visual_style.h"
#include "../text/desktop_fonts.h"
#include "../../native/composite/layer_types.h"
#include "../core/core.h"
#include "../input/host_scroll.h"
#include "../mount/stream.h"
#include "../value/values.h"
#include "../paint/polyline.h"
#include "../paint/svg_images.h"
#include "../vector/glyph-outline.h"
#include "../../native/core/vector/picture.h"
#include "../text/text_record.h"
#include "peach_core_closure_fields.h"
#if defined(PEACH_CORE_GPU)
#include "../../native/composite/layer_tree.h"
#include "../peach_core_gpu.h"
#include "../gpu/gpu_surface.h"
#endif
#include "../../native/scene_table.h"
#include "../../native/paint/gradient_paint.h"
#include "../../native/paint/mask_luminance.h"
#include "../../native/paint/image_paint.h"
#include "../../native/layout/layout.h"
#include "../../native/text/metric_policy.h"
#include "../../native/text/font_catalog.h"
#include "../../native/text/font_policy.h"
#include "../../native/text/text_record.h"
#include "../../native/text/word_fade.h"
#include "../../native/layout/inline_paragraph.h"
#include "../style/border_style.h"
#include "../core/css.h"
#include "../style/paint_style.h"
#include "../style/shadow_style.h"
#include "../style/text_style.h"
#include "../style/transform_style.h"
#include "../../native/core/style/style_entries.h"
#include "../../native/core/style/style_store.h"
#include "../../native/core/style/transform_style.h"
#include "include/core/SkCanvas.h"
#include "include/core/SkBlurTypes.h"
#include "include/core/SkColorSpace.h"
#include "include/core/SkData.h"
#include "include/core/SkFontMetrics.h"
#include "include/core/SkImage.h"
#include "include/core/SkImageGenerator.h"
#include "include/core/SkMaskFilter.h"
#include "include/core/SkPaint.h"
#include "include/core/SkPathBuilder.h"
#include "include/core/SkPicture.h"
#include "include/core/SkPictureRecorder.h"
#include "include/core/SkRRect.h"
#include "include/core/SkSamplingOptions.h"
#include "include/core/SkSurface.h"
#include "include/core/SkTextBlob.h"
#include "include/ports/SkFontMgr_empty.h"
#if defined(__ANDROID__)
#include "android-text.h"
#include "../../native/text/paragraph_shaper.h"
#endif
#if defined(SK_BUILD_FOR_IOS) || defined(SK_BUILD_FOR_MAC)
#include "include/ports/SkFontMgr_mac_ct.h"
#include "include/ports/SkTypeface_mac.h"
#endif
#if defined(SK_BUILD_FOR_WIN)
#include "include/ports/SkTypeface_win.h"
#endif
#if defined(SK_BUILD_FOR_IOS)
#include "include/core/SkStream.h"
#endif
#if defined(SK_BUILD_FOR_IOS) || defined(SK_BUILD_FOR_MAC)
#include "include/ports/SkCFObject.h"
#include <CoreText/CoreText.h>
#include <dispatch/dispatch.h>
#endif
#include "inline-text.h"
#include "../../native/text/text_pills.h"
#include "svg_image.h"
#include "include/core/SkGraphics.h"
#include "modules/skparagraph/include/FontCollection.h"
#include "modules/skparagraph/include/Paragraph.h"
#include "modules/skparagraph/include/ParagraphBuilder.h"
#include "modules/skparagraph/include/TypefaceFontProvider.h"
#include "modules/skunicode/include/SkUnicode_icu.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <future>
#include <unordered_map>
#include <map>
#include <span>
#include <unordered_set>

using namespace peach_core_impl;
using namespace skia::textlayout;

extern "C" {
int peach_gradient_layer_count(int);
void peach_paint_text_record(int, double, double, double, double, double, double,
    double, double, int, double, double, double, double);
void peach_paint_text_underlay(int, SkPicture*, const float*, size_t);
double* peach_scene_bookkeeping_clock();
void peach_scene_bookkeeping_reset(int, int);
void peach_paint_set_device(int, double, double, double, const double*);
int peach_scene_build_shadows(int, int, int, int, double, double, int);
int peach_scene_build_blend(int, int, int, int, int, int, int);
void peach_scene_build_gradient(int, int, int);
const double* peach_scene_absolute_position(int, int, int);
int peach_damage_create();
void peach_damage_add(int, int, double, double, double, double);
void peach_damage_end(int);
void peach_damage_dispose(int);
uint32_t peach_paint_node_flags(int);
void peach_layout_mark_dirty(int32_t);
uint32_t peach_layout_text_revision(int32_t);
void peach_layout_text_recipe(int32_t, uint32_t, double, double, double, double,
    double, double, double, double, double, double, double);
void peach_scene_set_picture(int, double, double, int, double);
void peach_scene_drop_leaf(int);
void peach_scene_set_picture_contents(int, double);
void peach_scene_set_inline_fragments(int, const double*, int);
void peach_scene_set_css_filter(int, int);
void peach_scene_set_css_backdrop_filter(int, int);
void peach_scene_presentation_changed(int);
}

namespace {
#if defined(PEACH_CORE_GPU)
constexpr uint32_t kScrollForeground = peach_core_gpu::kScrollViewport - 1;
#endif

using peach_text::PillText;

// the core's text nodes and faces for css inline formatting contexts
struct InlineSource final : peach_inline::Source {
  peach_core* core;
  explicit InlineSource(peach_core* owner) : core(owner) {}
  bool text(int32_t slot) override {
    return live(core, slot) && core->table->slot(slot).kind == PEACH_NODE_TEXT;
  }
  bool rightToLeft(int32_t slot) override { return peach_layout::rightToLeft(slot); }
  size_t textStart(int32_t slot) override { return peach_layout::initialLetterTextStart(slot); }
  std::string_view utf8(int32_t slot) override { return core->cold[slot].text; }
  uint64_t revision(int32_t slot) override { return peach_layout::inlineContentRevision(slot); }
  std::optional<peach_inline::FaceKey> faceKey(int32_t slot) override {
    const TextFace& text = textStyleFace(core->textStyles, core, slot);
    const auto lane = core->table->integers(slot);
    const auto bits = [](double value) { return std::bit_cast<uint64_t>(value); };
    const auto pair = [](uint32_t a, uint32_t b) { return uint64_t(a) | (uint64_t(b) << 32); };
    const bool clips = lane[peach_scene::kFlags] & peach_scene::kOverflowClip;
    const bool ellipsizes = text.ellipsizes && clips &&
        lane[peach_scene::kOverflowClipAxis] != peach_scene::ClipY;
    return peach_inline::FaceKey{bits(core->cold[slot].fontSize), bits(text.fontWeight),
        bits(text.lineHeight), bits(text.letterSpacing), bits(text.wordSpacing),
        bits(text.textIndent.value), bits(text.verticalOffset), pair(text.fontFamily, text.fontVariationSettings),
        pair(text.fontStyle, text.fontVariant), pair(text.textTransform, text.whiteSpace),
        pair(text.textAlign, text.textAlignLast), pair(text.lineClamp, uint32_t(text.verticalAlign)),
        pair(text.textIndent.unit, uint32_t(clips) | (uint32_t(ellipsizes) << 1)),
        pair(text.wrapStyle, text.hyphens | (uint32_t(text.wordBreak) << 8) |
                             (uint32_t(text.overflowWrap) << 16))};
  }
  peach_inline::Face face(int32_t slot) override {
    const TextFace& text = textStyleFace(core->textStyles, core, slot);
    peach_inline::Face face;
    face.fontSize = core->cold[slot].fontSize;
    face.weight = text.fontWeight;
    face.italic = text.fontStyle == PEACH_ENUM_fontStyle_italic;
    face.textTransform = static_cast<uint8_t>(text.textTransform);
    face.fontVariant = text.fontVariant;
    face.lineHeight = text.lineHeight;
    if (core->active->device.personality == PEACH_PERSONALITY_ANDROID)
      face.deviceScale = core->active->device.scale;
    face.letterSpacing = text.letterSpacing;
    face.clips = core->table->integers(slot)[peach_scene::kFlags] & peach_scene::kOverflowClip;
    face.ellipsizes = text.ellipsizes && face.clips &&
        core->table->integers(slot)[peach_scene::kOverflowClipAxis] != peach_scene::ClipY;
    face.wrapStyle = static_cast<peach_inline::Wrap>(text.wrapStyle);
    face.hyphens = static_cast<peach_inline::Hyphens>(text.hyphens);
    face.wordBreak = text.wordBreak;
    face.overflowWrap = text.overflowWrap;
    face.lineClamp = text.lineClamp;
    if (text.fontVariationSettings)
      for (const auto& axis : peach_text::fontVariationAxes(atomString(core, text.fontVariationSettings)))
        face.variations.push_back({axis.tag, static_cast<float>(axis.value)});
    face.families = inlineFamilies(text.fontFamily);
    resolveInlineSystemFont(face);
    face.wordSpacing = text.wordSpacing;
    face.textIndent = text.textIndent;
    face.verticalAlign = text.verticalAlign;
    face.verticalOffset = text.verticalOffset;
    face.whiteSpace = text.whiteSpace;
    switch (text.textAlignLast) {
      case PEACH_ENUM_textAlignLast_start: face.alignLast = peach_inline::kStart; break;
      case PEACH_ENUM_textAlignLast_left: face.alignLast = peach_inline::kLeft; break;
      case PEACH_ENUM_textAlignLast_end: face.alignLast = peach_inline::kEnd; break;
      case PEACH_ENUM_textAlignLast_right: face.alignLast = peach_inline::kRight; break;
      case PEACH_ENUM_textAlignLast_center: face.alignLast = peach_inline::kCenter; break;
      case PEACH_ENUM_textAlignLast_justify: face.alignLast = peach_inline::kJustify; break;
      default: face.alignLast = peach_inline::kAuto;
    }
    switch (text.textAlign) {
      case PEACH_ENUM_textAlign_justify: face.align = peach_inline::kJustify; break;
      case PEACH_ENUM_textAlign_center: face.align = peach_inline::kCenter; break;
      case PEACH_ENUM_textAlign_left: face.align = peach_inline::kLeft; break;
      case PEACH_ENUM_textAlign_right: face.align = peach_inline::kRight; break;
      case PEACH_ENUM_textAlign_end: face.align = peach_inline::kEnd; break;
      default: face.align = peach_inline::kStart;
    }
    return face;
  }
  FontCollection* fonts() override;
  const peach_inline::FontFamilies& inlineFamilies(uint32_t atom);
  std::vector<SkString> resolveFamilies(std::string_view list) const;
  // the families a font-family list names, before the catalog fallbacks
  std::vector<SkString> namedFamilies(std::string_view list) const;
  void resolveInlineSystemFont(peach_inline::Face& face) const;
  std::string_view systemFamily() const;
  std::vector<SkString> families() const;
  std::string_view platformFamily(const peach::css::FontFamilyName& family) const;
  struct InlineFamilies {
    uint64_t generation = 0;
    uint32_t atom = 0;
    peach_personality personality = PEACH_PERSONALITY_NONE;
    peach_inline::FontFamilies names;
  };
  std::array<InlineFamilies, 16> resolvedInlineFamilies;
};
}  // namespace

namespace {
struct SurfacePaint {
  sk_sp<SkSurface> target;
  SkPixmap pixels;
  using CssFontId = std::pair<uint64_t, size_t>;
  std::vector<CssFontId> cssFontOrder;
  struct CssFace { SkString family; sk_sp<SkTypeface> typeface; };
  std::map<CssFontId, CssFace> cssFaces;
  sk_sp<FontCollection> fonts;
  std::unique_ptr<peach_paint::CssViewTransition> viewTransition;
  bool viewTransitionPainted = false;
#if defined(PEACH_CORE_GPU)
  peach_core_gpu::SurfacePtr gpu;
  bool contentOnly = false;
  struct Content {
    peach_node node;
    double revision = -1, bounds = -1;
    int damage = -1, width = 0, height = 0, margin = 0;
    bool exclusionsChanged = false;
  };
  std::map<uint32_t, Content> contents;
  std::unordered_map<peach_node, uint32_t> contentOwners;
  std::unordered_map<uint32_t, peach_node> inlineContents;
  std::unordered_map<peach_node, uint32_t> inlineOwners;
  uint64_t contentsRevision = 0;
  uint64_t inlineContentsRevision = 0;
  peach_node contentRoot(uint32_t id) const {
    if (const auto found = inlineContents.find(id); found != inlineContents.end())
      return found->second;
    const auto found = contents.find(id);
    return found == contents.end() ? 0 : found->second.node;
  }
  bool frameExclusionsChanged = false;
  std::vector<double> mountPath;
  std::vector<uint64_t> mountOrder;
  std::vector<uint32_t> mountBranches;
  uint32_t mountEpoch = 0;
  double frameRevision = -1, frameBounds = -1;
  struct ScrollMoves {
    peach_node node = 0;
    double beforePaint = -1, beforeBounds = -1, paint = -1, bounds = -1;
    void add(peach_node moved, double nextPaint, double nextBounds) {
      if (node != moved || paint + 1 != nextPaint || bounds + 1 != nextBounds) {
        node = moved;
        beforePaint = nextPaint - 1;
        beforeBounds = nextBounds - 1;
      }
      paint = nextPaint;
      bounds = nextBounds;
    }
    bool covers(double fromPaint, double fromBounds, double toPaint, double toBounds) const {
      return paint >= 0 && beforePaint == fromPaint && beforeBounds == fromBounds &&
          paint == toPaint && bounds == toBounds;
    }
  };
  ScrollMoves scrollMoves, mountScrollMoves;
  struct MountRevision {
    std::unordered_set<peach_node> scrollAncestors;
    std::unordered_map<int, std::vector<int32_t>> children;
    std::unordered_map<int, int> paintParents;
    std::unordered_map<int, bool> unwrapped, empty, hidden;
    std::unordered_map<int, bool> needsBacking;
    double paint = -1, bounds = -1;
    uint64_t contents = 0, inlineContents = 0, topology = 0, liveness = 0, transaction = 0;
    uint32_t revision = 0;
    bool beginOrder = true;
  } mounts;
  struct ScrollWindow {
    peach_node node = 0;
    uint32_t parent = 0;
    peach_paint::ScrollViewport viewport;
    int width = 0, height = 0;
    double x = 0, y = 0, translatedX = NAN, translatedY = NAN;
    // of a backing that loops: whether it is painted, from which px past x or y, and what it holds
    bool filled = false;
    int first = 0;
    std::optional<peach_paint::PaintedBox> painted;
    uint64_t generation = 0;
    bool dark = false;
  };
  std::optional<ScrollWindow> scroll;
  int scrollDamage = -1;
  peach_node previousScrollMove = 0;
  peach_node lastHostedScroll = 0;
  std::unordered_map<peach_node, uint32_t> scrollSources;
  std::array<double, 9> publishedScrollSource{};
  bool scrollSourcesChanged = false, forwardsLayers = false, compositedHostScroll = false;
  uint64_t paintedContentsRevision = 0;
  uint64_t exclusionsRevision = ~uint64_t(0);
  std::shared_ptr<const std::vector<int32_t>> exclusions;
  // each image node's gpu layer by slot
  std::vector<peach_core_gpu::ClientLayerPtr> layers;
#endif
  int damage = -1;
  uint64_t deviceRevision = 0;
};

#if defined(PEACH_CORE_GPU)
uint32_t backingOwner(peach_core* core, const SurfacePaint& painter, int slot, bool projected) {
  for (int at = slot; at >= 0;) {
    const auto owner = painter.contentOwners.find(core->table->handle(at));
    if (owner != painter.contentOwners.end()) return owner->second;
    const int host = projected ? peach_paint::cssPaintParent(at) : -1;
    at = host >= 0 ? host : core->table->integers(at)[peach_scene::kParent];
  }
  return 1;
}

void contentExclusionChanged(peach_core* core, SurfacePaint& painter, int slot) {
  using namespace peach_scene;
  if (slot < 0) return;
  // the closest backing owns the cut in each of the layout and paint trees.
  for (const bool projected : {false, true}) {
    const int host = projected ? peach_paint::cssPaintParent(slot) : -1;
    const uint32_t owner = backingOwner(core, painter,
        host >= 0 ? host : core->table->integers(slot)[kParent], projected);
    if (owner == 1) painter.frameExclusionsChanged = true;
    else painter.contents.at(owner).exclusionsChanged = true;
  }
}
#endif
}

struct peach_core_impl::Painter {
  explicit Painter(peach_core* core) : source(core), engine(peach_inline::make(source, inlineParagraphFactory())) {}

  static peach_inline::ParagraphFactory* inlineParagraphFactory() {
#if defined(SK_BUILD_FOR_MAC) || defined(SK_BUILD_FOR_IOS)
    if (!std::getenv("PEACH_CSS_TEXT_SKPARAGRAPH")) return peach_inline::makeCoreTextParagraph;
#endif
    return nullptr;
  }
  InlineSource source;
  std::unique_ptr<peach_inline::Engine> engine;
  sk_sp<FontCollection> fonts;
  std::map<int, double> textClips;
  std::unordered_set<int> cssBlendSlots;
  std::unordered_set<int> cssBlendContexts;
  std::unordered_set<int> nextCssBlendContexts;
#if defined(SK_BUILD_FOR_MAC) || defined(SK_BUILD_FOR_IOS) || defined(__ANDROID__) || defined(SK_BUILD_FOR_WIN) || defined(__linux__)
  sk_sp<SkFontMgr> platformFonts;
#endif
#if defined(__linux__) && !defined(__ANDROID__)
  peach::desktop::FontFamilies<std::string> linuxFonts;
#endif
  sk_sp<SkFontMgr> customFonts;
  // painterAppFonts as of a generation
  sk_sp<SkFontMgr> appFonts;
  uint64_t appFontsGeneration = 0;
#if defined(SK_BUILD_FOR_IOS) || defined(SK_BUILD_FOR_MAC) || defined(__ANDROID__)
  // the host draws inline text from the engine's glyphs; a picture is recorded only for the
  // text a css effect or drawn scope's raster visits, and dropped at its next paint
  bool nativeInlineGlyphs = false;
  std::unordered_set<int> capturedInlineText;
#endif
#if defined(SK_BUILD_FOR_IOS) || defined(SK_BUILD_FOR_MAC)
  std::map<std::string, sk_sp<SkTypeface>> runtimeFaces;
  uint32_t lastPreparedFamily = 0;
  std::unordered_set<uint32_t> preparedFamilies;
#endif
#if defined(SK_BUILD_FOR_IOS)
  bool uiKit = false;
  std::unordered_set<int> cssFilterSlots;
#endif
  std::map<peach_surface, SurfacePaint> surfaces;
  std::unique_ptr<peach_text::FontCatalog> catalog;
  // a font or device change rebuilds every paragraph
  uint64_t generation = 1;
  struct Built {
    uint64_t revision = 0, paint = 0, generation = 0, device = 0;
  };
  std::vector<Built> built;
  std::vector<std::shared_ptr<Paragraph>> paragraphs;
  std::unordered_map<int, PillText> textPills;
#if defined(__ANDROID__)
  peach_text::ShapeAndPlaceParagraph* shapeAndPlace = nullptr;
  struct DrawnText {
    uint64_t paint = 0, generation = 0, device = 0;
    double width = 0, height = 0;
    struct FadeInk {
      sk_sp<SkPicture> picture;
      std::unique_ptr<Paragraph> paragraph;
      SkPoint origin;
    };
    std::unique_ptr<FadeInk> fade;
  };
  std::unordered_map<int, DrawnText> drawnText;
#endif
  std::vector<std::pair<peach_resource, sk_sp<SkImage>>> images;
  using PaintResources = std::unordered_map<int, std::vector<peach_resource>>;
  PaintResources maskResources, backgroundResources;
  struct PolylineCache { uint64_t revision = 0; double width = 0, height = 0; };
  struct VectorCache { uint64_t revision = 0; double width = 0, height = 0; bool viewportClip = true; };
  std::unordered_map<int, PolylineCache> polylines;
  std::unordered_map<int, VectorCache> vectors;
};

namespace {
SurfacePaint& surfacePaint(peach_core* core) {
  return core->painter->surfaces[core->active->surface];
}
const sk_sp<FontCollection>& surfaceFonts(peach_core* core) {
  const auto& surface = surfacePaint(core);
  return surface.fonts ? surface.fonts : core->painter->fonts;
}
// a family no manager knows falls to the first one with any font to give, which must be the system's
class AppFonts final : public skia::textlayout::TypefaceFontProvider {
  sk_sp<SkTypeface> onLegacyMakeTypeface(const char family[], SkFontStyle style) const override {
    return family ? onMatchFamilyStyle(family, style) : nullptr;
  }
};
void registerSurfaceFaces(const SurfacePaint& surface, skia::textlayout::TypefaceFontProvider& fonts) {
  for (auto id = surface.cssFontOrder.rbegin(); id != surface.cssFontOrder.rend(); ++id) {
    const auto& face = surface.cssFaces.at(*id);
    if (face.typeface) fonts.registerTypeface(face.typeface, face.family);
  }
}
void registerRuntimeFaces([[maybe_unused]] const Painter& painter,
    [[maybe_unused]] skia::textlayout::TypefaceFontProvider& fonts) {
#if defined(SK_BUILD_FOR_IOS) || defined(SK_BUILD_FOR_MAC)
  for (const auto& [name, face] : painter.runtimeFaces)
    fonts.registerTypeface(face, SkString(name.c_str()));
#endif
}
sk_sp<FontCollection> makeFonts(Painter& painter, const SurfacePaint* surface = nullptr) {
  auto fonts = sk_make_sp<FontCollection>();
#if defined(__ANDROID__)
  // inline_layout already caches single runs and active contexts; skparagraph's own cache duplicates them
  fonts->getParagraphCache()->turnOn(false);
#endif
  if (!painter.catalog) painter.catalog = std::make_unique<peach_text::FontCatalog>();
  auto dynamic = sk_make_sp<skia::textlayout::TypefaceFontProvider>();
  if (surface) registerSurfaceFaces(*surface, *dynamic);
  registerRuntimeFaces(painter, *dynamic);
  if (dynamic->countFamilies()) fonts->setDynamicFontManager(std::move(dynamic));
  fonts->setAssetFontManager(painter.catalog->provider());
#if defined(SK_BUILD_FOR_IOS) || defined(SK_BUILD_FOR_MAC)
  if (painter.platformFonts) fonts->setDefaultFontManager(painter.platformFonts, "Helvetica Neue");
  else
#elif defined(__ANDROID__)
  if (painter.platformFonts) fonts->setDefaultFontManager(painter.platformFonts, "sans-serif");
  else
#elif defined(SK_BUILD_FOR_WIN)
  if (painter.platformFonts)
    fonts->setDefaultFontManager(painter.platformFonts, peach::desktop::windowsFonts.system.data());
  else
#elif defined(__linux__)
  if (painter.platformFonts) fonts->setDefaultFontManager(painter.platformFonts, painter.linuxFonts.system.c_str());
  else
#endif
    fonts->disableFontFallback();
  return fonts;
}
void updateFonts(peach_core* core) {
  auto& painter = *core->painter;
  painter.fonts = makeFonts(painter);
  for (auto& [id, surface] : painter.surfaces)
    if (surface.fonts) surface.fonts = makeFonts(painter, &surface);
  ++painter.generation;
  for (int slot = 0; slot < capacity(core); ++slot)
    if (live(core, slot)) peach_layout::inlineContentChanged(slot);
}

peach_status rasterTarget(peach_core* core) {
  auto& painter = surfacePaint(core);
  if (painter.target) return PEACH_OK;
  const auto& device = core->active->device;
  const SkSurfaceProps props(device.personality == PEACH_PERSONALITY_IOS
      ? SkSurfaceProps::kIosTextMask_Flag : 0, kUnknown_SkPixelGeometry, 0, 1);
  auto target = SkSurfaces::Raster(SkImageInfo::Make(std::lround(device.width * device.scale),
      std::lround(device.height * device.scale), kRGBA_8888_SkColorType,
      kUnpremul_SkAlphaType, SkColorSpace::MakeSRGB()), &props);
  if (!target || !target->peekPixels(&painter.pixels)) return PEACH_E_NO_MEMORY;
  painter.target = std::move(target);
  if (painter.damage < 0) painter.damage = peach_damage_create();
  return PEACH_OK;
}

peach_text::WidthPolicy widthPolicy(uint32_t metrics) {
  switch (metrics) {
    case PEACH_TEXT_METRICS_PAPER:
    case PEACH_TEXT_METRICS_SWIFTUI: return peach_text::WidthPolicy::kWidestLine;
    case PEACH_TEXT_METRICS_UIKIT: return peach_text::WidthPolicy::kCeil;
    case PEACH_TEXT_METRICS_ANDROID: return peach_text::WidthPolicy::kAndroid;
    default: return peach_text::WidthPolicy::kFabric;
  }
}
peach_text::FontSelection selectRunFont(peach_core* core, const peach_font_descriptor* font) {
  std::vector<peach_text::FontAxisValue> axes;
  for (uint32_t i = 0; i < font->axis_count; ++i) axes.push_back({font->axes[i].tag, font->axes[i].value});
  std::vector<uint32_t> features;
  for (uint32_t i = 0; i < font->feature_count; ++i) features.push_back(font->features[i].tag);
  return core->painter->catalog->select(atomString(core, font->family), static_cast<int>(font->weight),
      font->italic != 0, font->size, axes.data(), axes.size(), features.data(), features.size());
}
double runLetterSpacing(peach_core* core, const peach_text_run& run, bool sfPro) {
  double spacing = std::isnan(run.letter_spacing) ? 0 : run.letter_spacing;
  if (sfPro && core->active->device.personality == PEACH_PERSONALITY_IOS) {
    spacing += peach_text::sfProTracking(fontDescriptor(core, run.font)->size, true);
  }
  return spacing;
}
bool pillRun(const peach_text_run& run) {
  return run.kind != PEACH_TEXT_RUN_ATTACHMENT && run.background[3] > 0 &&
      (run.background_radius > 0 || run.background_padding_x > 0);
}
PillText pillText(const peach_text_record& record) {
  PillText out;
  for (size_t index = 0; index < record.run_count; ++index) {
    const auto& run = record.runs[index];
    if (pillRun(run))
      out.add(run.start, run.end,
          {run.background[0], run.background[1], run.background[2], run.background[3]},
          run.background_radius, run.background_padding_x);
  }
  out.space(std::string_view(record.utf8, record.len));
  return out;
}
// a run's style: the face UIKit selects for its descriptor, then its paint
TextStyle runStyle(peach_core* core, const peach_text_run& run, bool androidPlacement = false) {
  auto& painter = *core->painter;
  const auto* font = fontDescriptor(core, run.font);
  peach_text::FontSelection selection;
  std::vector<SkString> families;
#if defined(__ANDROID__)
  // android draws with the families its layout resolved; the catalog holds only loaded fonts,
  // so its first would stand in for the system font
  constexpr bool platformFamilies = true;
#elif defined(SK_BUILD_FOR_WIN) || defined(__linux__)
  // desktop platform managers resolve installed faces; the catalog holds only loaded fonts
  const bool platformFamilies = painter.platformFonts != nullptr || androidPlacement;
#else
  const bool platformFamilies = androidPlacement;
#endif
  if (platformFamilies) {
    const auto family = atomString(core, font->family);
    families = painter.source.resolveFamilies(family == "System" || family == "system-ui"
        ? std::string_view{} : family);
    selection.weight = font->weight;
    selection.italic = font->italic != 0;
    for (uint32_t i = 0; i < font->axis_count; ++i)
      selection.coordinates.push_back({font->axes[i].tag, static_cast<float>(font->axes[i].value)});
  } else {
    selection = selectRunFont(core, font);
    families = painter.source.families();
    families.insert(families.begin(), selection.alias);
  }
  TextStyle style;
  style.setFontFamilies(families);
  const double scale = core->active->device.scale;
  const double size = androidPlacement ? peach_text::androidFontSize(font->size, 1,
      peach_text::AndroidTextSize::kTextAttributes, scale) : font->size;
  style.setFontSize(size);
  if ((androidPlacement || core->active->device.personality == PEACH_PERSONALITY_IOS) &&
      std::isfinite(run.line_height)) {
    const double height = androidPlacement ? peach_text::androidLineHeight(run.line_height, scale)
                                           : run.line_height;
    style.setHeight(height / size);
    style.setHeightOverride(true);
    style.setHalfLeading(true);
  }
  style.setFontStyle(SkFontStyle(selection.weight, SkFontStyle::kNormal_Width,
      selection.italic ? SkFontStyle::kItalic_Slant : SkFontStyle::kUpright_Slant));
  if (!selection.coordinates.empty()) {
    SkFontArguments arguments;
    arguments.setVariationDesignPosition({selection.coordinates.data(), static_cast<int>(selection.coordinates.size())});
    style.setFontArguments(arguments);
  }
  for (uint32_t i = 0; i < font->feature_count; ++i) {
    const uint32_t tag = font->features[i].tag;
    const char name[] = {char(tag >> 24), char(tag >> 16), char(tag >> 8), char(tag), 0};
    style.addFontFeature(SkString(name), static_cast<int>(font->features[i].value));
  }
  const double spacing = runLetterSpacing(core, run, selection.sfPro);
  if (spacing != 0) style.setLetterSpacing(spacing);
  const auto color = SkColor4f{run.color[0], run.color[1], run.color[2], run.color[3]};
  style.setColor(color.toSkColor());
  if (run.background[3] > 0 && !pillRun(run)) {
    SkPaint paint;
    paint.setColor4f({run.background[0], run.background[1], run.background[2], run.background[3]});
    style.setBackgroundColor(paint);
  }
  if (run.decoration) {
    int decoration = 0;
    if (run.decoration & PEACH_TEXT_DECORATION_UNDERLINE) decoration |= TextDecoration::kUnderline;
    if (run.decoration & PEACH_TEXT_DECORATION_LINE_THROUGH) decoration |= TextDecoration::kLineThrough;
    style.setDecoration(static_cast<TextDecoration>(decoration));
    style.setDecorationStyle(static_cast<TextDecorationStyle>(run.decoration_style));
    style.setDecorationColor(run.decoration_color[3] > 0
        ? SkColor4f{run.decoration_color[0], run.decoration_color[1], run.decoration_color[2],
              run.decoration_color[3]}.toSkColor()
        : color.toSkColor());
  }
  if (run.shadow_color[3] > 0)
    style.addShadow(TextShadow(SkColor4f{run.shadow_color[0], run.shadow_color[1], run.shadow_color[2],
        run.shadow_color[3]}.toSkColor(), SkPoint::Make(run.shadow_offset[0], run.shadow_offset[1]),
        run.shadow_radius));
  return style;
}
}  // namespace

FontCollection* InlineSource::fonts() { return surfaceFonts(core).get(); }
const peach_inline::FontFamilies& InlineSource::inlineFamilies(uint32_t atom) {
  const auto generation = core->painter->generation;
  const auto personality = core->active->device.personality;
  auto& entry = resolvedInlineFamilies[atom % resolvedInlineFamilies.size()];
  if (entry.generation != generation || entry.atom != atom || entry.personality != personality)
    entry = {generation, atom, personality, resolveFamilies(atomString(core, atom))};
  return entry.names;
}

void InlineSource::resolveInlineSystemFont(peach_inline::Face& face) const {
  if (core->active->device.personality != PEACH_PERSONALITY_IOS) return;
  const auto& painter = *core->painter;
#if defined(SK_BUILD_FOR_IOS)
  if (painter.platformFonts) return;
#endif
  const auto system = systemFamily();
  const auto& fonts = surfaceFonts(core);
  if (system.empty() || !fonts) return;
  const SkFontStyle style(static_cast<int>(face.weight), SkFontStyle::kNormal_Width,
      face.italic ? SkFontStyle::kItalic_Slant : SkFontStyle::kUpright_Slant);
  const auto matches = fonts->findTypefaces(*face.families, style);
  if (matches.empty()) return;
  SkString family;
  matches.front()->getFamilyName(&family);
  if (std::string_view(family.c_str(), family.size()) != system) return;
  std::vector<peach_text::FontAxisValue> axes;
  for (const auto& axis : face.variations) axes.push_back({axis.axis, axis.value});
  auto selection = painter.catalog->select(system, style.weight(), face.italic, face.fontSize,
      axes.data(), axes.size(), nullptr, 0);
  if (!selection.sfPro) return;
  auto families = *face.families;
  families.insert(families.begin(), selection.alias);
  face.families = std::move(families);
  face.variations = std::move(selection.coordinates);
}

std::vector<SkString> InlineSource::resolveFamilies(std::string_view list) const {
  auto result = namedFamilies(list);
  for (auto& family : families()) result.push_back(std::move(family));
  return result;
}
std::vector<SkString> InlineSource::namedFamilies(std::string_view list) const {
  std::vector<SkString> result;
  for (const auto& family : peach::css::fontFamilyNames(list)) {
    const auto resolved = platformFamily(family);
    result.emplace_back(resolved.data(), resolved.size());
  }
  if (result.empty()) {
    const auto system = systemFamily();
    result.emplace_back(system.data(), system.size());
  }
  return result;
}
std::string_view InlineSource::platformFamily(const peach::css::FontFamilyName& family) const {
  const auto& name = family.name;
#if defined(SK_BUILD_FOR_MAC)
  if (peach::css::cssEqual(name, "SF Pro Rounded")) return peach::desktop::macFonts.uiRounded;
  if (core->painter->platformFonts) return peach::desktop::macFonts.resolve(family);
#elif defined(SK_BUILD_FOR_IOS)
  if (core->painter->platformFonts) {
    if (name == "serif") return "Times New Roman";
    if (name == "sans-serif") return "Arial";
    if (peach::css::cssEqual(name, "system-ui") || peach::css::cssEqual(name, "-apple-system") ||
        peach::css::cssEqual(name, "ui-sans-serif") || peach::css::cssEqual(name, "ui-rounded") ||
        peach::css::cssEqual(name, "ui-serif") || peach::css::cssEqual(name, "ui-monospace"))
      return name;
    if (name == "monospace") return "Menlo";
  }
#elif defined(SK_BUILD_FOR_WIN)
  if (core->painter->platformFonts) return peach::desktop::windowsFonts.resolve(family);
#elif defined(__linux__) && !defined(__ANDROID__)
  if (core->painter->platformFonts) return core->painter->linuxFonts.resolve(family);
  if (core->active->device.personality == PEACH_PERSONALITY_NONE)
    return peach::desktop::linuxFonts(systemFamily()).resolve(family);
#endif
  if (core->active->device.personality == PEACH_PERSONALITY_IOS &&
      (name == "system-ui" || name == "-apple-system"))
    return systemFamily();
  return name;
}
std::string_view InlineSource::systemFamily() const {
#if defined(__ANDROID__)
  if (core->painter->platformFonts) return "sans-serif";
#elif defined(SK_BUILD_FOR_WIN)
  if (core->painter->platformFonts) return peach::desktop::windowsFonts.system;
#elif defined(__linux__)
  if (core->painter->platformFonts) return core->painter->linuxFonts.system;
#endif
  const auto& catalog = core->painter->catalog;
  return catalog ? catalog->systemFamily() : std::string_view{};
}
std::vector<SkString> InlineSource::families() const {
  const auto& catalog = core->painter->catalog;
  std::vector<SkString> result;
  if (!catalog) return result;
  const auto provider = catalog->provider();
  for (int index = 0; index < provider->countFamilies(); ++index) {
    SkString name;
    provider->getFamilyName(index, &name);
    result.push_back(std::move(name));
  }
  return result;
}

#if defined(_WIN32)
void peach_vector::shapeParagraphText(peach_core* core, const VectorText& text, GlyphOutline& output) {
  const auto& fonts = surfaceFonts(core);
  if (!fonts) return;
  TextStyle style;
  style.setFontFamilies(core->painter->source.resolveFamilies(text.family));
  style.setFontStyle(SkFontStyle(text.weight, SkFontStyle::kNormal_Width,
      text.italic ? SkFontStyle::kItalic_Slant : SkFontStyle::kUpright_Slant));
  style.setFontSize(text.size);
  style.setLetterSpacing(text.spacing);
  ParagraphStyle paragraphStyle;
  paragraphStyle.setTextStyle(style);
  paragraphStyle.turnHintingOff();
  auto builder = ParagraphBuilder::make(paragraphStyle, fonts, SkUnicodes::ICU::Make());
  builder->addText(text.text.data(), text.text.size());
  auto paragraph = builder->Build();
  paragraph->layout(std::numeric_limits<float>::infinity());
  const double y = text.y - paragraph->getAlphabeticBaseline();
  for (size_t line = 0; line < paragraph->lineNumber(); ++line) {
    double x = text.x;
    if (text.anchor) {
      LineMetrics metrics;
      if (paragraph->getLineMetricsAt(line, &metrics)) x -= text.anchor * metrics.fWidth;
    }
    SkPath path;
    paragraph->getPath(line, &path);
    peach_paint::css_clip::visitPath(path.makeOffset(x, y), [&](SkPath::Verb verb, const SkPoint* p) {
      switch (verb) {
        case SkPath::kMove_Verb: output.move(p[0].x(), p[0].y()); break;
        case SkPath::kLine_Verb: output.line(p[0].x(), p[0].y()); break;
        case SkPath::kQuad_Verb: output.quad(p[0].x(), p[0].y(), p[1].x(), p[1].y()); break;
        case SkPath::kCubic_Verb:
          output.cubic(p[0].x(), p[0].y(), p[1].x(), p[1].y(), p[2].x(), p[2].y());
          break;
        case SkPath::kClose_Verb: output.close(); break;
        default: break;
      }
    });
  }
}
#endif

namespace peach_core_impl {
#if defined(__ANDROID__)
static peach_text::ShapeAndPlaceParagraph shapeAndPlaceSkia;

std::string painterFontAsset(peach_core* core, const std::string& path) {
  auto data = androidAsset(path);
  if (!data) return {};
  auto& painter = *core->painter;
  return painter.catalog->add(painter.platformFonts->makeFromData(std::move(data)));
}

void painterUseAndroidFonts(peach_core* core) {
  core->painter->platformFonts = androidFonts();
  core->painter->shapeAndPlace = shapeAndPlaceSkia;
  core->painter->nativeInlineGlyphs = true;
  updateFonts(core);
}
#elif defined(__linux__)
void painterUseLinuxFonts(peach_core* core, sk_sp<SkFontMgr> manager, const char* system) {
  // skparagraph enumerates the whole family, so resolve aliases in fontconfig preference order first
  const auto preferred = [&](const char* name) -> std::string {
    auto face = manager->matchFamilyStyle(name, SkFontStyle());
    if (!face) return name;
    SkString family;
    face->getFamilyName(&family);
    return {family.c_str(), family.size()};
  };
  auto& painter = *core->painter;
  painter.linuxFonts = {preferred(system), preferred("sans-serif"), preferred("serif"), preferred("monospace")};
  painter.platformFonts = std::move(manager);
  updateFonts(core);
  relayoutAfterFontChange(core);
}
#endif
#if defined(SK_BUILD_FOR_IOS)
namespace {
enum class IOSSystemDesign { Default, Rounded, Serif, Monospaced };

std::optional<IOSSystemDesign> iosSystemDesign(const char* name) {
  if (!name) return std::nullopt;
  const std::string_view view(name);
  // the font registry resolves system families to "SF Pro" / "SF Pro Rounded", which iOS does not expose by name
  if (view == "SF Pro" || peach::css::cssEqual(view, "system-ui") ||
      peach::css::cssEqual(view, "-apple-system") || peach::css::cssEqual(view, "ui-sans-serif"))
    return IOSSystemDesign::Default;
  if (peach::css::cssEqual(view, "ui-rounded") || peach::css::cssEqual(view, "SF Pro Rounded") ||
      view == ".AppleSystemUIFontRounded")
    return IOSSystemDesign::Rounded;
  if (peach::css::cssEqual(view, "ui-serif") || view == ".AppleSystemUIFontSerif")
    return IOSSystemDesign::Serif;
  if (peach::css::cssEqual(view, "ui-monospace") || view == ".AppleSystemUIFontMonospaced")
    return IOSSystemDesign::Monospaced;
  return std::nullopt;
}

CGFloat iosSystemWeightTrait(int weight) {
  static constexpr std::pair<int, CGFloat> table[] = {
      {100, -0.80}, {200, -0.60}, {300, -0.40}, {400, 0.0},
      {500, 0.23},  {600, 0.30},  {700, 0.40},  {800, 0.56}, {900, 0.62},
  };
  if (weight <= table[0].first) return table[0].second;
  for (size_t i = 0; i + 1 < std::size(table); ++i) {
    if (weight <= table[i + 1].first) {
      const double t = double(weight - table[i].first) / double(table[i + 1].first - table[i].first);
      return table[i].second + t * (table[i + 1].second - table[i].second);
    }
  }
  return table[std::size(table) - 1].second;
}

sk_sp<SkTypeface> makeIOSSystemUITypeface(const SkFontStyle& style, IOSSystemDesign design) {
  sk_cfp<CTFontRef> base(CTFontCreateUIFontForLanguage(kCTFontUIFontSystem, 0.0, nullptr));
  if (!base) return nullptr;
  auto traits = sk_cfp<CFMutableDictionaryRef>(CFDictionaryCreateMutable(
      nullptr, 0, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks));
  if (design != IOSSystemDesign::Default) {
    CFStringRef designValue = design == IOSSystemDesign::Rounded ? CFSTR("NSCTFontUIFontDesignRounded")
        : design == IOSSystemDesign::Serif ? CFSTR("NSCTFontUIFontDesignSerif")
        : CFSTR("NSCTFontUIFontDesignMonospaced");
    CFDictionarySetValue(traits.get(), CFSTR("NSCTFontUIFontDesignTrait"), designValue);
  }
  const double weight = iosSystemWeightTrait(style.weight());
  auto weightValue = sk_cfp<CFNumberRef>(CFNumberCreate(nullptr, kCFNumberDoubleType, &weight));
  CFDictionarySetValue(traits.get(), kCTFontWeightTrait, weightValue.get());
  if (style.width() != SkFontStyle::kNormal_Width) {
    const double width = (std::clamp(style.width(), 1, 9) - 5) * 0.1;
    auto widthValue = sk_cfp<CFNumberRef>(CFNumberCreate(nullptr, kCFNumberDoubleType, &width));
    CFDictionarySetValue(traits.get(), kCTFontWidthTrait, widthValue.get());
  }
  const bool italic = style.slant() != SkFontStyle::kUpright_Slant;
  if (italic) {
    const uint32_t symbolic = kCTFontTraitItalic;
    auto symbolicValue = sk_cfp<CFNumberRef>(CFNumberCreate(nullptr, kCFNumberSInt32Type, &symbolic));
    CFDictionarySetValue(traits.get(), kCTFontSymbolicTrait, symbolicValue.get());
  }
  auto attrs = sk_cfp<CFMutableDictionaryRef>(CFDictionaryCreateMutable(
      nullptr, 0, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks));
  CFDictionarySetValue(attrs.get(), kCTFontTraitsAttribute, traits.get());
  sk_cfp<CTFontDescriptorRef> baseDesc(CTFontCopyFontDescriptor(base.get()));
  sk_cfp<CTFontDescriptorRef> styledDesc(
      CTFontDescriptorCreateCopyWithAttributes(baseDesc.get(), attrs.get()));
  sk_cfp<CTFontRef> font(CTFontCreateCopyWithAttributes(base.get(), 0.0, nullptr, styledDesc.get()));
  if (!font) font = std::move(base);
  if (italic && !(CTFontGetSymbolicTraits(font.get()) & kCTFontTraitItalic)) {
    sk_cfp<CTFontRef> slanted(
        CTFontCreateCopyWithSymbolicTraits(font.get(), 0.0, nullptr, kCTFontTraitItalic, kCTFontTraitItalic));
    if (slanted) font = std::move(slanted);
  }
  return SkMakeTypefaceFromCTFont(font.get());
}

class IOSSystemFontStyleSet final : public SkFontStyleSet {
 public:
  explicit IOSSystemFontStyleSet(IOSSystemDesign design) : design_(design) {}
  int count() override { return 1; }
  void getStyle(int, SkFontStyle* style, SkString* name) override {
    if (style) *style = SkFontStyle::Normal();
    if (name) *name = "Regular";
  }
  sk_sp<SkTypeface> createTypeface(int) override { return makeIOSSystemUITypeface(SkFontStyle::Normal(), design_); }
  sk_sp<SkTypeface> matchStyle(const SkFontStyle& pattern) override {
    return makeIOSSystemUITypeface(pattern, design_);
  }

 private:
  IOSSystemDesign design_;
};

class IOSSystemFontMgr final : public SkFontMgr {
 public:
  explicit IOSSystemFontMgr(sk_sp<SkFontMgr> base) : base_(std::move(base)) {}

 protected:
  int onCountFamilies() const override { return base_->countFamilies(); }
  void onGetFamilyName(int index, SkString* familyName) const override { base_->getFamilyName(index, familyName); }
  sk_sp<SkFontStyleSet> onCreateStyleSet(int index) const override { return base_->createStyleSet(index); }
  sk_sp<SkFontStyleSet> onMatchFamily(const char familyName[]) const override {
    if (const auto design = iosSystemDesign(familyName)) return sk_make_sp<IOSSystemFontStyleSet>(*design);
    return base_->matchFamily(familyName);
  }
  sk_sp<SkTypeface> onMatchFamilyStyle(const char familyName[], const SkFontStyle& style) const override {
    if (const auto design = iosSystemDesign(familyName)) return makeIOSSystemUITypeface(style, *design);
    return base_->matchFamilyStyle(familyName, style);
  }
  sk_sp<SkTypeface> onMatchFamilyStyleCharacter(const char familyName[], const SkFontStyle& style,
      const char* bcp47[], int bcp47Count, SkUnichar character) const override {
    return base_->matchFamilyStyleCharacter(
        iosSystemDesign(familyName) ? nullptr : familyName, style, bcp47, bcp47Count, character);
  }
  sk_sp<SkTypeface> onMakeFromData(sk_sp<SkData> data, int ttcIndex) const override {
    return base_->makeFromData(std::move(data), ttcIndex);
  }
  sk_sp<SkTypeface> onMakeFromStreamIndex(std::unique_ptr<SkStreamAsset> stream, int ttcIndex) const override {
    return base_->makeFromStream(std::move(stream), ttcIndex);
  }
  sk_sp<SkTypeface> onMakeFromStreamArgs(std::unique_ptr<SkStreamAsset> stream,
      const SkFontArguments& args) const override {
    return base_->makeFromStream(std::move(stream), args);
  }
  sk_sp<SkTypeface> onMakeFromFile(const char path[], int ttcIndex) const override {
    return base_->makeFromFile(path, ttcIndex);
  }
  sk_sp<SkTypeface> onLegacyMakeTypeface(const char familyName[], SkFontStyle style) const override {
    if (const auto design = iosSystemDesign(familyName)) return makeIOSSystemUITypeface(style, *design);
    return base_->legacyMakeTypeface(familyName, style);
  }

 private:
  sk_sp<SkFontMgr> base_;
};
}  // namespace
#endif

#if defined(SK_BUILD_FOR_IOS) || defined(SK_BUILD_FOR_MAC)
static sk_sp<SkFontMgr> makeCoreTextFontManager() {
  auto manager = SkFontMgr_New_CoreText(nullptr);
#if defined(SK_BUILD_FOR_IOS)
  return sk_make_sp<IOSSystemFontMgr>(std::move(manager));
#else
  return manager;
#endif
}

static const std::shared_future<sk_sp<SkFontMgr>>& coreTextFontManager() {
  static const auto manager = std::async(std::launch::async, [] {
    auto manager = makeCoreTextFontManager();
#if defined(SK_BUILD_FOR_MAC)
    // warm core text's default family lookup before the first layout
    manager->matchFamilyStyle(".AppleSystemUIFont", SkFontStyle());
#endif
    return manager;
  }).share();
  return manager;
}
void painterPrepareCoreText() { coreTextFontManager(); }
// core text caches family matching and each face's coverage process-wide, and the first layout
// reads both on the main thread, so a family's first style resolves them off it
static void prepareCoreTextFamilies(void* input) {
  const std::unique_ptr<std::vector<std::string>> families(static_cast<std::vector<std::string>*>(input));
  for (const auto& family : *families) {
    const sk_cfp<CFStringRef> name(CFStringCreateWithBytes(kCFAllocatorDefault,
        reinterpret_cast<const UInt8*>(family.data()), CFIndex(family.size()), kCFStringEncodingUTF8, false));
    if (!name) continue;
    const void* keys[] = {kCTFontFamilyNameAttribute};
    const void* values[] = {name.get()};
    const sk_cfp<CFDictionaryRef> attributes(CFDictionaryCreate(kCFAllocatorDefault, keys, values, 1,
        &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks));
    const sk_cfp<CTFontDescriptorRef> descriptor(CTFontDescriptorCreateWithAttributes(attributes.get()));
    const sk_cfp<CFArrayRef> faces(CTFontDescriptorCreateMatchingFontDescriptors(descriptor.get(), nullptr));
    for (CFIndex index = 0; faces && index < CFArrayGetCount(faces.get()); ++index) {
      const auto face = static_cast<CTFontDescriptorRef>(CFArrayGetValueAtIndex(faces.get(), index));
      const sk_cfp<CTFontRef> font(CTFontCreateWithFontDescriptor(face, 0, nullptr));
      const sk_cfp<CFCharacterSetRef> coverage(CTFontCopyCharacterSet(font.get()));
      const sk_cfp<CFArrayRef> languages(CTFontCopySupportedLanguages(font.get()));
    }
  }
}
void painterFontFamily(peach_core* core, uint32_t family) {
  auto& painter = *core->painter;
  if (family == painter.lastPreparedFamily) return;
  painter.lastPreparedFamily = family;
  if (!painter.preparedFamilies.insert(family).second) return;
  auto families = std::make_unique<std::vector<std::string>>();
  // the launch warm covers the system families, which core text refuses by name
  for (const auto& name : painter.source.namedFamilies(atomString(core, family)))
    if (!name.startsWith(".")) families->emplace_back(name.c_str(), name.size());
  if (families->empty()) return;
  dispatch_async_f(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), families.release(), prepareCoreTextFamilies);
}
void painterHostDrawsInlineGlyphs(peach_core* core) { core->painter->nativeInlineGlyphs = true; }
static void useCoreTextFonts(Painter& painter) {
  painter.platformFonts = coreTextFontManager().get();
  painter.fonts = makeFonts(painter);
}
#else
void painterFontFamily(peach_core*, uint32_t) {}
#endif
#if defined(SK_BUILD_FOR_IOS)
void painterUseCoreText(peach_core* core) {
  core->painter->uiKit = true;
  core->painter->nativeInlineGlyphs = true;
  useCoreTextFonts(*core->painter);
}
#endif

#if defined(SK_BUILD_FOR_IOS) || defined(SK_BUILD_FOR_MAC)
void painterCoreTextFontRegistered(peach_core* core, CTFontRef face, const char* name) {
  auto& painter = *core->painter;
  if (face) {
    auto typeface = SkMakeTypefaceFromCTFont(face);
    if (typeface) painter.runtimeFaces.insert_or_assign(name, std::move(typeface));
  }
  painter.platformFonts = makeCoreTextFontManager();
  updateFonts(core);
  relayoutAfterFontChange(core);
}

#endif

extern "C" void peach_scene_child_order_changed(int slot);

void painterStackingParent(int slot, int previous, int parent) {
  auto& members = peach_paint::cssStackingMembers;
  static std::vector<uint32_t> memberPos;
  if (previous >= 0 && size_t(slot) < memberPos.size()) {
    if (const uint32_t entry = memberPos[slot]; entry != 0) {
      auto& list = members[previous];
      const size_t idx = entry - 1;
      const int last = list.back();
      list[idx] = last;
      memberPos[last] = entry;
      list.pop_back();
      memberPos[slot] = 0;
    }
  }
  if (parent >= 0) {
    if (size_t(parent) >= members.size()) members.resize(size_t(parent) + 1);
    if (size_t(slot) >= memberPos.size()) memberPos.resize(size_t(slot) + 1);
    memberPos[slot] = static_cast<uint32_t>(members[parent].size() + 1);
    members[parent].push_back(slot);
  }
  if (previous >= 0) peach_scene_child_order_changed(previous);
  if (parent >= 0) peach_scene_child_order_changed(parent);
}

void painterCssBlendContexts(peach_core* core) {
  using namespace peach_scene;
  auto& painter = *core->painter;
  if (painter.cssBlendSlots.empty() && painter.cssBlendContexts.empty()) return;
  auto& next = painter.nextCssBlendContexts;
  next.clear();
  for (const int slot : painter.cssBlendSlots) {
    if (!peach_layout::usesCssLayout(slot) ||
        (core->table->integers(slot)[kFlags] & kDisplayContents)) continue;
    for (int at = core->table->integers(slot)[kParent]; at >= 0;
         at = core->table->integers(at)[kParent]) {
      if (peach_layout::usesCssLayout(at) && !(core->table->integers(at)[kFlags] & kDisplayContents) &&
          cssStackingContext(core, at)) {
        next.insert(at);
        break;
      }
    }
  }
  peach_paint::ensurePaintCapacity(capacity(core));
  const auto update = [&](int slot, bool isolated) {
    peach_paint::paintNodeFacts[slot].cssBlendIsolation = isolated;
    paintChanged(core, slot);
  };
  for (const int slot : painter.cssBlendContexts)
    if (!next.contains(slot)) update(slot, false);
  for (const int slot : next)
    if (!painter.cssBlendContexts.contains(slot)) update(slot, true);
  painter.cssBlendContexts.swap(next);
}

std::span<const int32_t> painterChildOrder(peach_core*, int slot, std::vector<int32_t>&) {
  return peach_paint::paintOrder(slot);
}
Painter* painterCreate(peach_core* core) {
  const auto* clock = peach_scene_bookkeeping_clock();
  core->paintGen = clock[0];
  core->boundsGen = clock[1];
  auto* painter = new Painter(core);
#if defined(SK_BUILD_FOR_MAC)
  useCoreTextFonts(*painter);
#elif defined(SK_BUILD_FOR_WIN)
  painter->platformFonts = SkFontMgr_New_DirectWrite();
  painter->fonts = makeFonts(*painter);
#endif
  peach_layout::setInlineEngine(painter->engine.get());
  return painter;
}
void painterDestroy(Painter* painter) {
  peach_layout::setInlineEngine(nullptr);
  delete painter;
}
uint32_t painterExtension(const char* name) {
#if defined(PEACH_STAGE_CORE)
  if (!std::strcmp(name, "stage-v1")) return 1;
#endif
#if defined(PEACH_CORE_GPU)
  if (!std::strcmp(name, "gpu-v1")) return 1;
#endif
  return !std::strcmp(name, "closure-v1") || !std::strcmp(name, "text-v1") ? 1 : 0;
}
void painterUseDevice(const peach_device& device) {
  peach_paint_set_device(device.personality, device.width, device.height, device.scale,
                         device.corner_radii);
}
peach_status painterDevice(peach_core* core, const peach_device& device) {
  painterUseDevice(device);
  auto& painter = surfacePaint(core);
  ++painter.deviceRevision;
#if defined(PEACH_CORE_GPU)
  painter.frameRevision = -1;
  for (auto& [id, content] : painter.contents) content.revision = -1;
#endif
  painter.target.reset();
  painter.pixels.reset();
  painter.viewTransition.reset();
  painter.viewTransitionPainted = false;
  return PEACH_OK;
}
void painterSurfaceDestroyed(peach_core* core) {
  auto& painter = surfacePaint(core);
  if (painter.damage >= 0) peach_damage_dispose(painter.damage);
#if defined(PEACH_CORE_GPU)
  for (const auto& [id, content] : painter.contents)
    if (content.damage >= 0) peach_damage_dispose(content.damage);
  if (painter.scrollDamage >= 0) peach_damage_dispose(painter.scrollDamage);
#endif
  core->painter->surfaces.erase(core->active->surface);
}
static void releasePaintResources(peach_core* core, int slot, Painter::PaintResources& resources) {
  if (const auto previous = resources.find(slot); previous != resources.end()) {
    for (auto id : previous->second) if (id) peach_resource_release(core, id);
    resources.erase(previous);
  }
}

[[clang::noinline]] static void releaseBorderImage(peach_core* core, int slot) {
  auto& images = peach_paint::cssBorderImages;
  if (auto old = peach_paint::cssBorderImagePosition(slot); old != images.end() && old->slot == slot) {
    const auto resource = old->resource;
    images.erase(old);
    peach_resource_release(core, resource);
  }
}

static void bindPaintResources(peach_core* core, int slot, Painter::PaintResources& resources,
    size_t count, std::string_view (*imageUrl)(int, size_t), std::vector<sk_sp<SkImage>>& decoded,
    std::vector<std::shared_ptr<peach_paint::SvgImage>>* vectors = nullptr,
    bool maskSourceOnly = false) {
  std::vector<peach_resource> handles;
  decoded.clear();
  if (vectors) vectors->clear();
  for (size_t i = 0; i < count; ++i) {
    const auto url = imageUrl(slot, i);
    if (url.empty()) continue;
    handles.resize(count);
    decoded.resize(count);
    peach_resource_create(core, url.data(), url.size(), &handles[i]);
    const auto& images = core->painter->images;
    const auto existing = std::find_if(images.begin(), images.end(),
        [&](const auto& image) { return image.first == handles[i]; });
    const auto* resource = resourceOf(core, handles[i]);
    if (vectors && resource && resource->svg && (!maskSourceOnly || resource->svg->hasMaskSource)) {
      vectors->resize(count);
      (*vectors)[i] = resource->svg;
    } else if (maskSourceOnly && resource && resource->svg)
      decoded[i] = resource->svg->raster(resource->svg->size(), 1);
    else if (existing != images.end()) decoded[i] = existing->second;
  }
  releasePaintResources(core, slot, resources);
  if (!handles.empty()) {
    const auto& stored = resources.emplace(slot, std::move(handles)).first->second;
    for (auto id : stored) if (auto* resource = resourceOf(core, id)) loadResource(core, *resource);
  }
}

void painterPurgeTextCaches(peach_core* core) {
  auto& painter = *core->painter;
  painter.engine->purgeCache();
  if (painter.fonts) painter.fonts->clearCaches();
  for (auto& [id, surface] : painter.surfaces)
    if (surface.fonts) surface.fonts->clearCaches();
  SkGraphics::PurgeAllCaches();
}

void painterRetire(peach_core* core, int slot) {
  core->painter->engine->retire(slot);
  if (core->painter->cssBlendSlots.erase(slot) || core->painter->cssBlendContexts.contains(slot))
    cssProjectionSubtreeChanged(core, slot);
  core->painter->cssBlendContexts.erase(slot);
#if defined(SK_BUILD_FOR_IOS) || defined(SK_BUILD_FOR_MAC) || defined(__ANDROID__)
  core->painter->capturedInlineText.erase(slot);
#endif
#if defined(SK_BUILD_FOR_IOS)
  core->painter->cssFilterSlots.erase(slot);
#endif
  core->painter->textClips.erase(slot);
  core->painter->textPills.erase(slot);
#if defined(__ANDROID__)
  core->painter->drawnText.erase(slot);
#endif
  peach_scene_bookkeeping_reset(slot, 0);
  peach_style_store::resetAuthored(slot);
  if (static_cast<size_t>(slot) < peach_paint::paintNodeFacts.size()) {
    auto& facts = peach_paint::paintNodeFacts[slot];
    facts.backface = facts.gradientMask = facts.cssClip = false;
    facts.cssBlendIsolation = false;
    facts.flags &= ~(peach_paint::kNodeSingularTransform | peach_paint::kNodeTextInput |
                     peach_paint::kNodePlaceholder);
    facts.noteScale = peach_paint::CanvasNoteScale::none;
    facts.canvasOutline = false;
  }
  peach_paint::setCanvasProps(slot, {});
  releasePaintResources(core, slot, core->painter->maskResources);
  releasePaintResources(core, slot, core->painter->backgroundResources);
  releaseBorderImage(core, slot);
  core->painter->polylines.erase(slot);
  core->painter->vectors.erase(slot);
  peach_scene_set_inline_fragments(slot, nullptr, 0);
  peach_scene_set_css_filter(slot, 0);
  peach_scene_set_css_backdrop_filter(slot, 0);
  auto& paragraphs = core->painter->paragraphs;
  if (static_cast<size_t>(slot) < paragraphs.size()) paragraphs[slot].reset();
  auto& built = core->painter->built;
  if (static_cast<size_t>(slot) < built.size()) built[slot] = {};
#if defined(PEACH_CORE_GPU)
  auto& layers = surfacePaint(core).layers;
  if (static_cast<size_t>(slot) < layers.size()) layers[slot].reset();
#endif
}
void observeCssPaintInsets(int slot) {
  const auto* shape = peach_paint::css_clip::parsedShape(slot);
  const int geometry = shape ? shape->box : 0;
  peach_layout::observeMarginBox(slot, geometry == 3);
  bool observe = peach_style_store::gradientNeedsContentInsets(slot) ||
      geometry == 1 || geometry == 2;
  for (size_t i = 0; !observe && i < peach_style_store::gradientMaskCount(slot); ++i) {
    const auto mask = peach_style_store::gradientMaskOptions(slot, i);
    observe = mask.origin || (mask.clip && mask.clip != 3);
  }
  peach_layout::observeContentInsets(slot, observe);
}

static void buildNodeShadows(peach_core* core, int slot) {
  if (!(core->table->integers(slot)[peach_scene::kPaintBits] & peach_scene::kPaintShadow)) return;
  using namespace peach_style_store;
  const auto* frame = core->table->doubles(slot);
  const bool legacy = shadowReach(slot).legacy;
  const int flags = (legacy ? 1 : 0) |
      (legacy && !shadowCastsFromPath(slot, core->active->device.dark) ? 2 : 0) |
      (core->active->device.dark ? 4 : 0);
  peach_scene_build_shadows(slot, slot, slot, flags,
      frame[peach_scene::kWidth], frame[peach_scene::kHeight], 0);
}

bool painterStyleQueues(uint32_t field) {
  switch (field) {
    case PEACH_FIELD_clipPath:
    case PEACH_FIELD_filter: case PEACH_FIELD_backdropFilter:
    case PEACH_FIELD_visibility:
    case PEACH_FIELD_backfaceVisibility: case PEACH_FIELD_boxShadow:
    case PEACH_FIELD_shadowOffset: case PEACH_FIELD_direction:
    case PEACH_FIELD_mixBlendMode: case PEACH_FIELD_isolation:
    case PEACH_FIELD_transform: case PEACH_FIELD_transformOrigin:
      return false;
    default:
      return true;
  }
}

void painterStyle(peach_core* core, int slot, const peach_style_entry& entry, size_t count,
                  PainterStyleQueue* pending) {
  if (pending) {
    if (entry.field == PEACH_FIELD_transform || entry.field == PEACH_FIELD_transformOrigin) return;
    if (painterStyleQueues(entry.field)) {
      queuePainterStyle(*pending, entry, count);
      return;
    }
    flushPainterStyles(slot, *pending);
  }
  if (entry.field == PEACH_FIELD_clipPath) {
    peach_style_store::applyStyleEntries(slot, &entry, count);
    observeCssPaintInsets(slot);
    peach_paint::retainedChanged(slot);
    return;
  }
  if (entry.field == PEACH_FIELD_filter || entry.field == PEACH_FIELD_backdropFilter) {
    const bool backdrop = entry.field == PEACH_FIELD_backdropFilter;
    bool active = false;
    bool keyframes = false;
    if (entry.unit == PEACH_STYLE_TEXT) {
      const std::string text(peach_style_store::styleText(entry));
      std::string_view source(text);
      if (source.starts_with('@')) {
        keyframes = true;
        source.remove_prefix(1);
        bool first = true;
        while (!source.empty()) {
          const auto end = source.find('\n');
          auto frame = source.substr(0, end);
          const bool last = frame.starts_with('!');
          if (last) frame.remove_prefix(1);
          peach_paint::appendCssFilterKeyframe(slot, backdrop, peach_filter_ops::readCssFilter(frame, peach_filter_ops::input()), first,
                                             last, frame.find("url(") != std::string_view::npos);
          first = false;
          if (end == std::string_view::npos) break;
          source.remove_prefix(end + 1);
        }
        active = peach_paint::sampleCssFilterKeyframes(slot, backdrop, 0, 0);
      } else {
        // a leading tilde takes the currently painted list as the starting value.
        const bool transition = source.starts_with('~');
        if (transition) source.remove_prefix(1);
        const int opCount = peach_filter_ops::readCssFilter(source, peach_filter_ops::input());
        if (transition)
          active = peach_paint::startCssFilterTransition(slot, backdrop, opCount);
        else if (backdrop)
          peach_scene_set_css_backdrop_filter(slot, opCount);
        else
          peach_scene_set_css_filter(slot, opCount);
        if (!transition) active = opCount != 0;
      }
    } else if (entry.unit == PEACH_STYLE_NUMBER) {
      active = entry.value[2] == 1
          ? peach_paint::sampleCssFilterKeyframes(slot, backdrop, entry.value[0], entry.value[1])
          : peach_paint::sampleCssFilterTransition(slot, backdrop, entry.value[0], entry.value[1] == 1);
    } else if (backdrop) {
      peach_scene_set_css_backdrop_filter(slot, 0);
    } else {
      peach_scene_set_css_filter(slot, 0);
    }
    peach_paint::retainedChanged(slot);
#if defined(SK_BUILD_FOR_IOS)
    if (!backdrop && core->table->slot(slot).kind == PEACH_NODE_BOX) {
      auto& slots = core->painter->cssFilterSlots;
      if (peach_paint::cssHasForegroundFilter(slot)) slots.insert(slot);
      else slots.erase(slot);
    }
#endif
    if (backdrop) {
      auto& bits = core->table->integers(slot)[peach_scene::kPaintBits];
      bits &= ~peach_scene::kPaintMaterial;
      if (active) bits |= peach_scene::kPaintMaterial;
    } else if ((active || keyframes) && core->propertyMotionPresenter && entry.unit != PEACH_STYLE_NUMBER) {
      valuesUseCoreBackgroundColor(core, slot);
    }
    return;
  }
  if (entry.field == PEACH_FIELD_transform || entry.field == PEACH_FIELD_transformOrigin) return;
  if (entry.field == PEACH_FIELD_backfaceVisibility) {
    peach_paint::ensurePaintCapacity(capacity(core));
    peach_paint::paintNodeFacts[slot].backface =
        entry.unit != PEACH_STYLE_UNSET && entry.value[0] == PEACH_ENUM_backfaceVisibility_hidden;
  }
  if (entry.field == PEACH_FIELD_boxShadow && entry.unit != PEACH_STYLE_UNSET && entry.unit != PEACH_STYLE_LIST) {
    peach_style_entry shadow[8] = {
      {entry.field, PEACH_STYLE_LIST, {1}},
      {entry.field, PEACH_STYLE_LIST, {6}},
      {entry.field, PEACH_STYLE_NUMBER, {entry.value[0]}},
      {entry.field, PEACH_STYLE_NUMBER, {entry.value[1]}},
      {entry.field, PEACH_STYLE_NUMBER, {entry.value[2]}},
      {entry.field, PEACH_STYLE_NUMBER, {entry.value[3]}},
      {entry.field, PEACH_STYLE_UNSET, {}},
      {entry.field, PEACH_STYLE_UNSET, {}},
    };
    peach_style_store::applyStyleEntries(slot, shadow, 8);
    paintStyleFill(core, slot);
    buildNodeShadows(core, slot);
    return;
  }
  if (entry.field == PEACH_FIELD_shadowOffset && entry.unit != PEACH_STYLE_UNSET) {
    auto offset = entry;
    offset.value[2] = offset.value[3] = 1;
    peach_style_store::applyStyleEntries(slot, &offset, 1);
    return;
  }
  if (entry.field == PEACH_FIELD_direction) {
    auto direction = entry;
    direction.field = PEACH_FIELD_writingDirection;
    direction.value[0] = entry.value[0] == PEACH_ENUM_direction_rtl
        ? PEACH_ENUM_writingDirection_rtl : PEACH_ENUM_writingDirection_ltr;
    peach_style_store::applyStyleEntries(slot, &direction, 1);
    return;
  }
  peach_style_store::applyStyleEntries(slot, &entry, count);
  if (entry.field == PEACH_FIELD_boxShadow) {
    paintStyleFill(core, slot);
    buildNodeShadows(core, slot);
    return;
  }
  if (entry.field == PEACH_FIELD_mixBlendMode || entry.field == PEACH_FIELD_isolation) {
    if (entry.field == PEACH_FIELD_mixBlendMode) {
      auto& slots = core->painter->cssBlendSlots;
      const bool changed = peach_style_store::visualBlendMode(slot)
          ? slots.insert(slot).second : slots.erase(slot) != 0;
      if (changed) cssProjectionSubtreeChanged(core, slot);
    }
    using namespace peach_scene;
    constexpr int mask = kPaintMixBlend | kPaintBlendLayer | kPaintFillBlend |
        (kPaintBlendMask << kPaintBlendShift);
    auto& bits = core->table->integers(slot)[kPaintBits];
    const int blend = peach_scene_build_blend(slot, slot, slot, slot, slot, slot, 0);
    bits = (bits & ~mask) | (blend & mask);
  }
}

bool painterClipContains(int slot, const double* lanes, double x, double y) {
  if (!peach_paint::nodeFacts(slot).cssClip) return true;
  namespace clip = peach_paint::css_clip;
  auto* shape = clip::parsedShape(slot);
  if (!shape) return true;
  const float width = lanes[peach_scene::kWidth], height = lanes[peach_scene::kHeight];
  if (shape->legacy && !clip::legacyRect(*shape, width, height).contains(x, y)) return false;
  return shape->type == 'n' || clip::resolve(*shape, slot, width, height, lanes + peach_scene::kRadii).contains(x, y);
}
void painterStyleLayout(peach_core* core, int slot) {
  buildNodeShadows(core, slot);
  painterTransformChanged(core, slot);
}
void painterTransformChanged(peach_core* core, int slot) {
  using namespace peach_style_store;
  if (core->cold[slot].hasTransform) peach_paint::ensurePaintCapacity(capacity(core));
  if (static_cast<size_t>(slot) < peach_paint::paintNodeFacts.size()) {
    auto& flags = peach_paint::paintNodeFacts[slot].flags;
    flags = (flags & ~peach_paint::kNodeSingularTransform) |
      (transformStyleSingular(core, slot) ? peach_paint::kNodeSingularTransform : 0);
  }
  if (!core->cold[slot].hasTransform) {
    if (!transformActive(slot)) return;
    const peach_style_entry unset{PEACH_FIELD_transform, PEACH_STYLE_UNSET, {}};
    transformStyleSet(slot, &unset, 1);
    return;
  }
  setResolvedTransform(slot, transformStyleMatrix(core, slot));
}
static std::unique_ptr<Paragraph> buildParagraph(peach_core* core, const peach_text_record* record,
    const PillText& pills, const sk_sp<FontCollection>& fonts, bool androidPlacement = false) {
  ParagraphStyle style;
  style.setTextStyle(runStyle(core, record->runs[0], androidPlacement));
  style.setApplyRoundingHack(false);
  if (androidPlacement) {
    style.turnSubpixelOff();
    style.setAdvanceRoundingScale(core->active->device.scale);
  }
  const auto& props = record->paragraph;
  if (props.number_of_lines) {
    style.setMaxLines(props.number_of_lines);
    if (props.ellipsize_mode != PEACH_ELLIPSIZE_CLIP) style.setEllipsis(u"…");
  }
  const bool rtl = props.writing_direction == PEACH_ENUM_writingDirection_rtl;
  style.setTextDirection(rtl ? TextDirection::kRtl : TextDirection::kLtr);
  switch (props.text_align) {
    case PEACH_ENUM_textAlign_center: style.setTextAlign(TextAlign::kCenter); break;
    case PEACH_ENUM_textAlign_right: style.setTextAlign(TextAlign::kRight); break;
    case PEACH_ENUM_textAlign_justify: style.setTextAlign(TextAlign::kJustify); break;
    case PEACH_ENUM_textAlign_end: style.setTextAlign(TextAlign::kEnd); break;
    default: style.setTextAlign(TextAlign::kStart); break;
  }
  if (core->active->device.personality == PEACH_PERSONALITY_IOS) {
    style.turnHintingOff();
    style.turnSubpixelOff();
    style.setCoreTextGlyphs(true);
    style.setLocalBaselineScale(core->active->device.scale);
    style.setDeferOverlongWords(true);
    // textkit holds every line at the paragraph style's minimum and maximum line
    // height, where per-run half leading would grow a line around a run in
    // another face (inline code)
    const auto& first = record->runs[0];
    if (std::isfinite(first.line_height)) {
      const auto& text = style.getTextStyle();
      StrutStyle strut;
      strut.setStrutEnabled(true);
      strut.setForceStrutHeight(true);
      strut.setFontFamilies(text.getFontFamilies());
      strut.setFontStyle(text.getFontStyle());
      strut.setFontSize(text.getFontSize());
      strut.setHeight(first.line_height / text.getFontSize());
      strut.setHeightOverride(true);
      strut.setHalfLeading(true);
      style.setStrutStyle(strut);
    }
  }
  auto builder = ParagraphBuilder::make(style, fonts, SkUnicodes::ICU::Make());
  const auto& kerns = pills.kerns;
  auto kern = kerns.begin();
  for (size_t index = 0; index < record->run_count; ++index) {
    const auto& run = record->runs[index];
    if (run.kind == PEACH_TEXT_RUN_ATTACHMENT) {
      const double width = std::isnan(run.attachment_size[0]) ? 0 : run.attachment_size[0];
      const double height = std::isnan(run.attachment_size[1]) ? 0 : run.attachment_size[1];
      builder->pushStyle(runStyle(core, run, androidPlacement));
      builder->addPlaceholder(PlaceholderStyle(width, height, PlaceholderAlignment::kBaseline,
          TextBaseline::kAlphabetic, height));
      builder->pop();
      continue;
    }
    const auto text = runStyle(core, run, androidPlacement);
    const auto add = [&](const TextStyle& with, size_t from, size_t to) {
      builder->pushStyle(with);
      builder->addText(record->utf8 + from, to - from);
      builder->pop();
    };
    size_t at = run.start;
    for (; kern != kerns.end() && kern->first < run.end; ++kern) {
      if (kern->first < at) continue;
      size_t next = kern->first + 1;
      while (next < run.end && (static_cast<unsigned char>(record->utf8[next]) & 0xc0) == 0x80) ++next;
      if (kern->first > at) add(text, at, kern->first);
      auto spaced = text;
      spaced.setLetterSpacing(text.getLetterSpacing() + kern->second);
      add(spaced, kern->first, next);
      at = next;
    }
    if (at < run.end) add(text, at, run.end);
  }
  return builder->Build();
}

void painterPrepareText(peach_core* core, int slot) {
  auto& painter = *core->painter;
  // text in a css inline formatting context is laid out and painted by the inline engine
  if (peach_layout::inBlockFlow(slot)) return;
  const auto* record = textRecord(core, slot);
  const auto& fonts = surfaceFonts(core);
  if (!fonts || !record) return;
  if (painter.built.size() <= static_cast<size_t>(slot)) painter.built.resize(capacity(core));
  auto& built = painter.built[slot];
  const auto device = surfacePaint(core).deviceRevision;
  const bool compatible = built.generation == painter.generation && built.device == device;
  if (built.paint == record->paint_revision && compatible) return;
  auto pills = pillText(*record);
  const auto previous = painter.textPills.find(slot);
  // a paint change can split an attributed range and add padding to the line.
  const bool kernsChanged = previous == painter.textPills.end()
      ? !pills.kerns.empty() : previous->second.kerns != pills.kerns;
  const bool measure = built.revision != record->revision || !compatible || kernsChanged;
  built = {record->revision, record->paint_revision, painter.generation, device};
  if (painter.paragraphs.size() <= static_cast<size_t>(slot)) painter.paragraphs.resize(slot + 1);
  auto& paragraph = painter.paragraphs[slot];
  paragraph = buildParagraph(core, record, pills, fonts);
  if (!pills.pills.empty()) painter.textPills.insert_or_assign(slot, std::move(pills));
  else if (previous != painter.textPills.end()) painter.textPills.erase(previous);
  size_t length = 0;
  for (size_t index = 0; index < record->len; ++index) {
    const unsigned char byte = record->utf8[index];
    if ((byte & 0xc0) != 0x80) length += byte >= 0xf0 ? 2 : 1;
  }
  peach_layout_text_policy(slot, 1, core->active->device.scale);
  if (measure) peach_layout_mark_dirty(slot);
  peach_layout::retainParagraph(slot, paragraph);
  const auto& props = record->paragraph;
  peach_layout_text_recipe(slot, peach_layout_text_revision(slot),
      1 / core->active->device.scale, core->active->device.personality == PEACH_PERSONALITY_IOS ? 0.001 : 0,
      length, NAN, 0, 0, 0,
      static_cast<int>(widthPolicy(props.metrics)),
      static_cast<int>(props.metrics != PEACH_TEXT_METRICS_ANDROID ? peach_text::HeightPolicy::kCeil
          : atomString(core, fontDescriptor(core, record->runs[0].font)->family).empty()
          ? peach_text::HeightPolicy::kAndroidSystem
          : peach_text::HeightPolicy::kRaw),
      0, 0);
}

size_t utf16Units(const peach_text_record& record, size_t offset);

#if defined(__ANDROID__)
static sk_sp<SkPicture> shapeAndPlaceSkia(peach_core* core, const peach_text_record& record,
                                       const peach_rect& content, std::unique_ptr<Paragraph>* shaped, SkPoint* origin) {
  const auto& fonts = surfaceFonts(core);
  if (!fonts || !record.len || content.width <= 0 || content.height <= 0) return nullptr;
  const auto pills = pillText(record);
  auto paragraph = buildParagraph(core, &record, pills, fonts, true);
  paragraph->layout(content.width);
  double y = 0;
  const auto& run = record.runs[0];
  const auto* font = fontDescriptor(core, run.font);
  const double* baselines = peach_layout_text_baselines(slotOf(core, record.node));
  if (baselines && std::isfinite(baselines[0]) && baselines[0] > 0) {
    y = baselines[0] - paragraph->getAlphabeticBaseline();
  } else if (record.paragraph.include_font_padding && !font->family && !std::isfinite(run.line_height)) {
    const double scale = core->active->device.scale;
    const double size = peach_text::androidFontSize(font->size, 1,
        peach_text::AndroidTextSize::kTextAttributes, scale);
    const auto metrics = peach_text::androidSystemMetrics(size * scale, 1 / scale, NAN, true);
    y = metrics.ascent + metrics.paddingTop - paragraph->getAlphabeticBaseline();
  }
  SkPictureRecorder recorder;
  const auto rect = SkRect::MakeXYWH(content.x, content.y, content.width, content.height);
  auto* canvas = recorder.beginRecording(rect);
  canvas->clipRect(rect);
  canvas->translate(content.x, content.y + y);
  if (!pills.pills.empty()) {
    std::vector<LineMetrics> lines;
    paragraph->getLineMetrics(lines);
    peach_text::drawPills(canvas, *paragraph, std::string_view(record.utf8, record.len),
        [&](size_t at) { return utf16Units(record, at); }, pills.pills, lines, {}, content.width);
  }
  paragraph->paint(canvas, 0, 0);
  if (shaped) {
    *shaped = std::move(paragraph);
    *origin = SkPoint::Make(content.x, content.y + y);
  }
  return recorder.finishRecordingAsPicture();
}

void painterSetDrawnText(peach_core* core, int slot, bool drawn) {
  auto& painter = *core->painter;
  const bool ordinary = !peach_layout::inBlockFlow(slot) && !textSpan(core, slot);
  const auto* record = drawn && ordinary && painter.shapeAndPlace ? textRecord(core, slot) : nullptr;
  auto& kind = core->table->integers(slot)[peach_scene::kPaintKind];
  if (!record) {
    if (painter.drawnText.erase(slot)) {
      peach_scene_drop_leaf(slot);
      if (ordinary && kind != peach_scene::kKindSkip) kind = peach_scene::kKindText;
    }
    return;
  }
  const auto* frame = core->table->doubles(slot);
  const double scale = core->active->device.scale;
  const auto snap = [scale](double value) { return std::floor(value * scale + 0.5) / scale; };
  const double x = frame[peach_scene::kX], y = frame[peach_scene::kY];
  const double width = snap(x + frame[peach_scene::kWidth]) - snap(x);
  const double height = snap(y + frame[peach_scene::kHeight]) - snap(y);
  const auto device = surfacePaint(core).deviceRevision;
  auto [previous, fresh] = painter.drawnText.try_emplace(slot, Painter::DrawnText{});
  auto& placed = previous->second;
  kind = peach_scene::kKindPicture;
  const bool fading = textFadeActive(core, record->node);
  if (!fresh && placed.paint == record->paint_revision && placed.generation == painter.generation &&
      placed.device == device && placed.width == width && placed.height == height &&
      (!fading || placed.fade)) return;
  const double* insets = record->content_insets;
  const peach_rect content{snap(insets[3]), snap(insets[0]),
      width - snap(insets[3]) - snap(insets[1]), height - snap(insets[0]) - snap(insets[2])};
  placed = {record->paint_revision, painter.generation, device, width, height};
  if (fading) placed.fade = std::make_unique<Painter::DrawnText::FadeInk>();
  const auto picture = painter.shapeAndPlace(core, *record, content,
      placed.fade ? &placed.fade->paragraph : nullptr, placed.fade ? &placed.fade->origin : nullptr);
  if (placed.fade) placed.fade->picture = picture;
  peach_scene_set_picture_contents(slot, peach::pointerLane(picture.get()));
}

bool painterApplyDrawnTextFade(peach_core* core, peach_node node,
    std::span<const peach_text::WordFadeSpan> fades) {
  const int slot = surfaceSlot(core, node);
  auto& drawn = core->painter->drawnText;
  const auto found = drawn.find(slot);
  if (found == drawn.end()) return false;
  auto& ink = found->second.fade;
  if (!ink) return true;
  if (fades.empty()) {
    peach_scene_set_picture_contents(slot, peach::pointerLane(ink->picture.get()));
    ink.reset();
    return true;
  }
  if (!ink->picture) return true;
  SkPictureRecorder recorder;
  const auto bounds = ink->picture->cullRect();
  auto* canvas = recorder.beginRecording(bounds);
  canvas->saveLayer(bounds, nullptr);
  canvas->drawPicture(ink->picture);
  SkPaint mask;
  mask.setBlendMode(SkBlendMode::kDstIn);
  for (const auto& span : fades) {
    mask.setAlphaf(span.alpha);
    for (const auto& box : ink->paragraph->getRectsForRange(span.start, span.end,
        RectHeightStyle::kIncludeLineSpacingMiddle, RectWidthStyle::kTight)) {
      const auto rect = box.rect.makeOffset(ink->origin);
      canvas->drawRect(rect, mask);
    }
  }
  canvas->restore();
  const auto picture = recorder.finishRecordingAsPicture();
  peach_scene_set_picture_contents(slot, peach::pointerLane(picture.get()));
  return true;
}
#endif
namespace {
std::vector<InlineDecorationStroke> inlineDecorationStrokes(peach_core* core, int slot,
    const std::vector<peach_inline::Glyphs>& glyphs, bool* hasDecorations = nullptr) {
  return peach_inline::decorationStrokes(slot, glyphs, *core->table,
      [&](int at) -> std::optional<peach_inline::DecorationStyle> {
        const auto& face = textStyleFace(core->textStyles, core, at);
        if (!face.textDecorationLine) return std::nullopt;
        const auto& node = core->cold[at];
        const auto* color = face.set & kSetDecorationColor ? face.textDecorationColor : node.color;
        return peach_inline::DecorationStyle{face.textDecorationLine, face.textDecorationStyle,
            {color[0], color[1], color[2], color[3]}, static_cast<float>(node.fontSize),
            face.textDecorationThickness, face.textUnderlineOffset};
      }, hasDecorations);
}

struct InlineSelectionBox {
  size_t start, end;
  SkRect rect;
  bool rtl;
};

std::vector<InlineSelectionBox> inlineSelectionBoxes(peach_core* core, int slot) {
  std::vector<InlineSelectionBox> boxes;
  const auto* fragments = peach_layout::inlineFragments(slot);
  if (!fragments) return boxes;
  const auto& glyphs = core->painter->engine->glyphs(slot);
  std::vector<size_t> offsets{core->cold[slot].text.size()};
  for (const auto& run : glyphs) {
    offsets.insert(offsets.end(), run.sourceOffsets.begin(), run.sourceOffsets.end());
    if (run.ellipsizedLine) offsets.push_back(run.ellipsizedLine->sourceEnd);
  }
  std::ranges::sort(offsets);
  for (const auto& run : glyphs) {
    const auto& starts = run.sourceOffsets;
    for (size_t index = 0; index < starts.size();) {
      size_t next = index + 1;
      while (next < starts.size() && starts[next] == starts[index]) ++next;
      const auto end = std::upper_bound(offsets.begin(), offsets.end(), starts[index]);
      const auto fragment = std::find_if(fragments->begin(), fragments->end(), [&](const auto& piece) {
        return run.baseline >= piece.y && run.baseline <= piece.y + piece.height;
      });
      if (end != offsets.end() && fragment != fragments->end()) {
        const float left = run.positions[index].x();
        const float right = std::min<float>(fragment->x + fragment->width,
            next < starts.size() ? run.positions[next].x()
              : run.positions[next - 1].x() + run.font.getWidth(run.ids[next - 1]));
        if (right > left)
          boxes.push_back({starts[index], *end, SkRect::MakeLTRB(left, fragment->y,
              right, fragment->y + fragment->height),
              starts.front() > starts.back()});
      }
      index = next;
    }
  }
  return boxes;
}

void inlineSelectionRects(peach_core* core, int slot, std::vector<SkRect>& rects) {
  const auto ranges = textSelectedRanges(core, slot);
  if (ranges.empty()) return;
  for (const auto& box : inlineSelectionBoxes(core, slot)) {
    if (!std::ranges::any_of(ranges, [&](const auto& range) {
          return box.start < range.second && box.end > range.first;
        })) continue;
    if (!rects.empty() && rects.back().top() == box.rect.top() &&
        rects.back().bottom() == box.rect.bottom() && rects.back().right() == box.rect.left())
      rects.back().join(box.rect);
    else rects.push_back(box.rect);
  }
}
}  // namespace

#if defined(SK_BUILD_FOR_IOS) || defined(SK_BUILD_FOR_MAC) || defined(__ANDROID__)
const std::vector<peach_inline::Glyphs>* painterInlineGlyphs(
    peach_core* core, peach_node node, InlineTextInk& ink,
    std::vector<InlineDecorationStroke>& decorations, CssSelectionPaint& selection,
    std::vector<SkRect>& selectionRects, bool nativeSelection) {
  const int slot = slotOf(core, node);
  if (slot < 0 || !live(core, slot) || !peach_layout::inBlockFlow(slot)) return nullptr;
  ink.face = &textStyleFace(core->textStyles, core, slot);
  ink.revision = core->cold[slot].inlineInkRevision;
  const auto& glyphs = core->painter->engine->glyphs(slot);
  decorations = inlineDecorationStrokes(core, slot, glyphs, &ink.decorated);
  selection = cssStyleSelection(core, slot, !nativeSelection);
  if (nativeSelection || selection.color || selection.background) inlineSelectionRects(core, slot, selectionRects);
  ink.decorated |= selection.color.has_value() || selection.background.has_value();
  return &glyphs;
}
#endif

#if defined(SK_BUILD_FOR_IOS) || defined(SK_BUILD_FOR_MAC)
const float* painterInlineTint(peach_core* core, peach_node node, uint64_t inkRevision) {
  const int slot = slotOf(core, node);
  if (slot < 0 || !live(core, slot) || !peach_layout::inBlockFlow(slot) ||
      core->cold[slot].inlineInkRevision != inkRevision) return nullptr;
  const auto selection = cssStyleSelection(core, slot);
  if (selection.color || selection.background) return nullptr;
  const auto& face = textStyleFace(core->textStyles, core, slot);
  return face.set & kSetFillColor ? face.textFillColor : core->cold[slot].color;
}
#endif

static sk_sp<SkPicture> inlinePicture(peach_core* core, int slot, SkRect& backingBounds) {
  auto& painter = *core->painter;
  std::vector<sk_sp<SkTextBlob>> blobs;
  SkRect ink = SkRect::MakeEmpty();
  const auto& glyphs = painter.engine->glyphs(slot);
  const bool ios = core->active->device.personality == PEACH_PERSONALITY_IOS;
  const float scale = static_cast<float>(core->active->device.scale);
  for (const peach_inline::Glyphs& run : glyphs) {
    SkTextBlobBuilder builder;
    SkFont font = run.font;
    if (ios) {
      font.setSubpixel(true);
      font.setBaselineSnap(false);
    }
#ifdef PEACH_WPT_TEXT_HINTING
    // the freetype wpt oracle uses slight hinting for its instruction text.
    if (core->active->device.personality == PEACH_PERSONALITY_NONE)
      font.setHinting(SkFontHinting::kSlight);
#endif
    const auto& buffer = builder.allocRunPos(font, static_cast<int>(run.ids.size()));
    std::copy(run.ids.begin(), run.ids.end(), buffer.glyphs);
    if (ios && scale > 0) {
      SkPoint* dst = buffer.points();
      for (size_t index = 0; index < run.positions.size(); ++index) {
        const SkPoint& src = run.positions[index];
        dst[index] = SkPoint::Make(std::floor(src.fX * scale) / scale, src.fY);
      }
    } else {
      std::copy(run.positions.begin(), run.positions.end(), buffer.points());
    }
    auto blob = builder.make();
    ink.join(blob->bounds());
    blobs.push_back(std::move(blob));
  }
  SkPictureRecorder recorder;
  const TextFace& face = textStyleFace(core->textStyles, core, slot);
  const auto decorations = inlineDecorationStrokes(core, slot, glyphs);
  const auto selection = cssStyleSelection(core, slot);
  std::vector<SkRect> selectionRects;
  if (selection.color || selection.background) {
    inlineSelectionRects(core, slot, selectionRects);
    for (const auto& bounds : selectionRects) ink.join(bounds);
  }
  peach_inline::includeDecorationBounds(ink, decorations);
  peach_inline::includeDecorationBounds(backingBounds, decorations);
  const auto* shadowColor = face.textShadowColor;
  const float sigma = face.textShadowRadius * 0.5;
  if (shadowColor[3] > 0 && !ink.isEmpty()) {
    SkRect shadow = ink.makeOffset(face.textShadowOffsetX, face.textShadowOffsetY);
    shadow.outset(3 * sigma, 3 * sigma);
    ink.join(shadow);
  }
  SkCanvas* canvas = recorder.beginRecording(ink);
  SkPaint paint;
  paint.setAntiAlias(true);
  if (selection.background) {
    const auto& rgba = *selection.background;
    paint.setColor4f({rgba[0], rgba[1], rgba[2], rgba[3]});
    for (const auto& bounds : selectionRects) canvas->drawRect(bounds, paint);
  }
  if (shadowColor[3] > 0) {
    paint.setColor4f({shadowColor[0], shadowColor[1], shadowColor[2], shadowColor[3]});
    if (sigma > 0) paint.setMaskFilter(SkMaskFilter::MakeBlur(kNormal_SkBlurStyle, sigma));
    for (const auto& blob : blobs)
      canvas->drawTextBlob(blob, face.textShadowOffsetX, face.textShadowOffsetY, paint);
    paint.setMaskFilter(nullptr);
  }
  peach_inline::drawDecorations(canvas, decorations, false);
  const float* fill = face.set & kSetFillColor ? face.textFillColor : core->cold[slot].color;
  paint.setColor(SkColor4f{fill[0], fill[1], fill[2], fill[3]}.toSkColor());
  for (const auto& blob : blobs) canvas->drawTextBlob(blob, 0, 0, paint);
  if (selection.color && !selectionRects.empty()) {
    SkPathBuilder clip;
    for (const auto& rect : selectionRects) clip.addRect(rect);
    canvas->save();
    canvas->clipPath(clip.detach());
    const auto& rgba = *selection.color;
    paint.setColor4f({rgba[0], rgba[1], rgba[2], rgba[3]});
    for (const auto& blob : blobs) canvas->drawTextBlob(blob, 0, 0, paint);
    canvas->restore();
  }
  peach_inline::drawDecorations(canvas, decorations, true);
  return recorder.finishRecordingAsPicture();
}

static void recordInlineGlyphs(peach_core* core, int slot) {
  const auto& device = core->active->device;
  const auto* dimensions = core->table->doubles(slot);
  auto bounds = SkRect::MakeWH(dimensions[peach_scene::kWidth], dimensions[peach_scene::kHeight]);
  auto picture = inlinePicture(core, slot, bounds);
  if (device.personality == PEACH_PERSONALITY_IOS)
    picture = peach_inline::rasterPicture(picture, bounds, device.scale, device.width, device.height);
  peach_scene_set_picture(slot, peach::pointerLane(picture.get()), -1, 0, 0);
}

#if defined(__ANDROID__)
uint64_t painterAndroidTextRevision(peach_core* core, peach_node node) {
  const int slot = slotOf(core, node);
  if (slot < 0 || !peach_layout::inBlockFlow(slot)) return 0;
  return core->cold[slot].inlineTextRevision;
}
#endif

// how far each left-aligned line moves right to make room for the padding of a
// pill it starts with, within the slack the line leaves, sharing that slack with
// the padding of an unkerned pill it ends with (PeachText.mm computePillLinePad)
void painterText(peach_core* core, int slot, const peach_rect& frame, bool tintOnly) {
  auto& painter = *core->painter;
#if defined(SK_BUILD_FOR_IOS) || defined(SK_BUILD_FOR_MAC) || defined(__ANDROID__)
  if (painter.capturedInlineText.erase(slot)) peach_scene_drop_leaf(slot);
#endif
  // text in an inline formatting context paints the glyphs its layout placed
  if (peach_layout::inBlockFlow(slot)) {
#if defined(__ANDROID__)
    if (painter.drawnText.erase(slot)) peach_scene_drop_leaf(slot);
#endif
    auto& node = core->cold[slot];
    ++node.inlineTextRevision;
    if (!tintOnly) node.inlineInkRevision = node.inlineTextRevision;
    core->table->integers(slot)[peach_scene::kPaintKind] = peach_scene::kKindPicture;
#if defined(SK_BUILD_FOR_IOS) || defined(SK_BUILD_FOR_MAC) || defined(__ANDROID__)
    if (painter.nativeInlineGlyphs) return;
#endif
    recordInlineGlyphs(core, slot);
    return;
  }
#if defined(__ANDROID__)
  if (painter.drawnText.contains(slot)) {
    painterSetDrawnText(core, slot, true);
    return;
  }
#endif
  core->table->integers(slot)[peach_scene::kPaintKind] = peach_scene::kKindText;
#if defined(SK_BUILD_FOR_IOS)
  if (painter.uiKit && textShaper(core)) return;
#endif
  auto& paragraphs = painter.paragraphs;
  if (slot >= static_cast<int>(paragraphs.size()) || !paragraphs[slot]) return;
  auto& paragraph = paragraphs[slot];
  // the paragraph lays out and draws in the content box, inside padding and border
  const auto* record = textRecord(core, slot);
  const double* insets = record->content_insets;
  const double width = std::max(0.0, frame.width - insets[1] - insets[3]);
  const double height = std::max(0.0, frame.height - insets[0] - insets[2]);
  paragraph->layout(width);
  const auto pills = painter.textPills.find(slot);
  const bool hasPills = pills != painter.textPills.end();
  std::vector<LineMetrics> lines;
  if (hasPills) paragraph->getLineMetrics(lines);
  std::vector<float> shifts;
  const auto utf16 = [&](size_t at) { return utf16Units(*record, at); };
  // skparagraph includes half tracking at a left-aligned leading edge while
  // coretext starts at the origin, and textkit floors glyph origins where skia rounds
  double offsetX = 0;
  if (core->active->device.personality == PEACH_PERSONALITY_IOS) {
    const auto& props = record->paragraph;
    const bool rtl = props.writing_direction == PEACH_ENUM_writingDirection_rtl;
    const bool leftAligned = props.text_align == PEACH_ENUM_textAlign_left ||
        props.text_align == PEACH_ENUM_textAlign_justify ||
        (!rtl && props.text_align != PEACH_ENUM_textAlign_center &&
            props.text_align != PEACH_ENUM_textAlign_right &&
            props.text_align != PEACH_ENUM_textAlign_end);
    if (leftAligned && hasPills && props.text_align != PEACH_ENUM_textAlign_justify)
      shifts = peach_text::pillLineShifts(lines, pills->second.pills, width, utf16);
    if (leftAligned && record->run_count > 0) {
      const auto selection = selectRunFont(core, fontDescriptor(core, record->runs[0].font));
      offsetX = -runLetterSpacing(core, record->runs[0], selection.sfPro) / 2;
    }
    offsetX -= 0.5 / core->active->device.scale;
  }
  sk_sp<SkPicture> underlay;
  const auto ranges = textSelectedRanges(core, slot);
  if (!ranges.empty() || hasPills) {
    SkPictureRecorder recorder;
    auto* canvas = recorder.beginRecording(SkRect::MakeWH(width, height));
    if (hasPills) peach_text::drawPills(canvas, *paragraph, std::string_view(record->utf8, record->len),
        utf16, pills->second.pills, lines, shifts, width);
    SkPaint highlight;
    highlight.setColor(SkColorSetARGB(88, 72, 134, 242));
    const std::string_view text(record->utf8, record->len);
    for (const auto& [start, end] : ranges) {
      const auto first = peach::utf16(text.substr(0, start)).size();
      const auto last = first + peach::utf16(text.substr(start, end - start)).size();
      for (const auto& box : paragraph->getRectsForRange(first, last, RectHeightStyle::kMax, RectWidthStyle::kTight))
        canvas->drawRect(box.rect, highlight);
    }
    underlay = recorder.finishRecordingAsPicture();
  }
  peach_paint_text_underlay(slot, underlay.get(), shifts.data(), shifts.size());
  peach_paint_text_record(slot, peach::pointerLane(paragraph.get()),
      core->active->device.scale, 1, insets[3], insets[0], 0, offsetX, 0, 0, width, height, 0, NAN);
}
static void preparePolyline(peach_core* core, int slot) {
  uint64_t revision = 0;
  const auto line = polylineRead(core, slot, &revision);
  auto& versions = core->painter->polylines;
  const auto* geometry = core->table->doubles(slot);
  if (line.count && (versions[slot].revision != revision ||
      versions[slot].width != geometry[peach_scene::kWidth] || versions[slot].height != geometry[peach_scene::kHeight])) {
    const auto picture = peachPolylinePicture(line);
    core->table->integers(slot)[peach_scene::kPaintKind] = peach_scene::kKindPicture;
    peach_scene_set_picture_contents(slot, peach::pointerLane(picture.get()));
    versions[slot] = {revision, geometry[peach_scene::kWidth], geometry[peach_scene::kHeight]};
  } else if (!line.count && versions.erase(slot)) {
    peach_scene_set_picture(slot, 0, -1, 0, 0);
    core->table->integers(slot)[peach_scene::kPaintKind] = peach_scene::kKindBox;
  }
  if (line.count) core->table->integers(slot)[peach_scene::kPaintKind] = peach_scene::kKindPicture;
}
bool painterGradientValid(const peach_style_entry& entry, size_t span) {
  return peach_style_store::gradientStyleValid(&entry, span);
}
static void backgroundGlyphPaths(peach_core* core, int slot, SkPoint offset, SkPathBuilder& builder) {
  using namespace peach_scene;
  const auto* fields = core->table->integers(slot);
  if (fields[kPaintKind] == kKindSkip) return;
  if (core->table->slot(slot).kind == PEACH_NODE_TEXT) {
    for (const auto& run : core->painter->engine->glyphs(slot)) {
      struct GlyphPath {
        const SkPoint* position;
        SkPoint offset;
        SkPathBuilder& builder;
      } glyph{run.positions.data(), offset, builder};
      run.font.getPaths(run.ids, [](const SkPath* path, const SkMatrix& matrix, void* user) {
        auto& glyph = *static_cast<GlyphPath*>(user);
        const SkPoint position = *glyph.position++ + glyph.offset;
        if (!path) return;
        auto transform = matrix;
        transform.postTranslate(position.x(), position.y());
        glyph.builder.addPath(*path, transform);
      }, &glyph);
    }
    return;
  }
  for (int child = fields[kFirstChild]; child >= 0; child = core->table->integers(child)[kNextSibling]) {
    const auto* d = core->table->doubles(child);
    backgroundGlyphPaths(core, child, offset + SkPoint::Make(d[kX], d[kY]), builder);
  }
}

static void updateBackgroundTextClip(peach_core* core, int slot) {
  if (!(core->table->integers(slot)[peach_scene::kPaintBits] & peach_scene::kPaintGradient)) return;
  const auto& background = peach_style_store::gradientPainter(slot);
  if (!background || !background->hasTextClip) return;
  SkPathBuilder builder;
  backgroundGlyphPaths(core, slot, {}, builder);
  auto path = builder.detach();
  if (background->textClip == path) return;
  background->textClip = std::move(path);
  ++core->cold[slot].localPaintRevision;
  peach_paint::retainedChanged(slot);
  mountChanged(core, slot, kMountSelf);
  layersChanged(core, slot);
}

void painterLayoutTextClips(peach_core* core) {
  for (auto& [slot, revision] : core->painter->textClips) {
    const double stamp = core->table->doubles(slot)[peach_scene::kSubGen];
    if (stamp == revision) continue;
    updateBackgroundTextClip(core, slot);
    revision = stamp;
  }
}

[[clang::noinline]] static void painterBorderImage(peach_core* core, int slot, const peach_style_entry& entry) {
  peach_paint::BorderImage image{slot, {}};
  if (entry.unit != PEACH_STYLE_UNSET) {
    const auto* record = &entry;
    image.fill = entry.value[1] != 0;
    using Repeat = peach_style_store::border::ImageRepeat;
    image.repeat = {static_cast<Repeat>(entry.value[2]), static_cast<Repeat>(entry.value[3])};
    std::copy_n(record[1].value, 4, image.slices.begin());
    const auto source = static_cast<size_t>(entry.value[0]);
    if (source >= 6) {
      using Unit = peach_style_store::border::ImageWidth::Unit;
      for (size_t i = 0; i < image.widths.size(); ++i) {
        const auto& width = record[2 + i];
        const auto unit = width.unit == PEACH_STYLE_AUTO ? Unit::Auto
            : width.unit == PEACH_STYLE_POINT ? Unit::Length : Unit::Border;
        image.widths[i] = {unit, width.value[0], width.value[1]};
      }
    }
    if (source == 10)
      for (size_t i = 0; i < image.outsets.size(); ++i) {
        const auto& outset = record[6 + i];
        image.outsets[i] = {outset.value[0], outset.unit == PEACH_STYLE_POINT};
      }
    const auto text = peach_style_store::styleText(record[source]);
    if (record[source].value[1]) image.gradient = text;
    else peach_resource_create(core, text.data(), text.size(), &image.resource);
  }
  releaseBorderImage(core, slot);
  auto* resource = resourceOf(core, image.resource);
  borderStyleImage(core->borderStyles, core, slot, resource || image.generated());
  if (resource) {
    image.vector = resource->svg;
    const auto& decoded = core->painter->images;
    const auto found = std::find_if(decoded.begin(), decoded.end(), [&](const auto& item) {
      return item.first == image.resource;
    });
    if (found != decoded.end()) image.image = found->second;
  }
  if (resource || image.generated())
    peach_paint::cssBorderImages.insert(peach_paint::cssBorderImagePosition(slot), std::move(image));
  if (resource) loadResource(core, *resource);
  peach_paint::retainedChanged(slot);
  paintChanged(core, slot);
  layersChanged(core, slot);
}

void painterBackgroundScroll(int slot, const std::array<double, 2>& extent) {
  if (peach_style_store::backgroundSetScrollExtent(slot, extent))
    peach_scene_presentation_changed(slot);
}

void painterFixedBackgroundsMoved(peach_core* core, int scroll) {
  for (int slot : peach_style_store::fixedBackgroundSlots()) {
    if (scroll >= 0) {
      int parent = core->table->integers(slot)[peach_scene::kParent];
      while (parent >= 0 && parent != scroll)
        parent = core->table->integers(parent)[peach_scene::kParent];
      if (parent != scroll) continue;
    }
    peach_paint::retainedChanged(slot);
    paintChanged(core, slot);
    layersChanged(core, slot);
  }
}

void painterGradient(peach_core* core, int slot, const peach_style_entry& entry, size_t span) {
  using namespace peach_style_store;
  if (entry.field == PEACH_FIELD_borderImage) {
    painterBorderImage(core, slot, entry);
    return;
  }
  gradientStyleSet(slot, &entry, span);
  if (entry.field == PEACH_FIELD_maskImage) {
    auto& masks = core->painter->maskResources;
    if (const auto& mask = gradientMaskPainter(slot)) {
      bindPaintResources(core, slot, masks, gradientMaskCount(slot), gradientMaskImageUrl,
                         mask->images, &mask->vectors, true);
    } else {
      releasePaintResources(core, slot, masks);
    }
    observeCssPaintInsets(slot);
    peach_paint::retainedChanged(slot);
    return;
  }
  if (entry.field == PEACH_FIELD_backgroundAttachment && backgroundHasLocalAttachment(slot)) {
    const auto* scroll = cssScrollFor(core, slot);
    if (scroll && scroll->programAxes)
      painterBackgroundScroll(slot, {scrollContentExtent(core, slot, true), scrollContentExtent(core, slot, false)});
  }
  if (entry.field == PEACH_FIELD_backgroundOrigin || entry.field == PEACH_FIELD_backgroundClip)
    observeCssPaintInsets(slot);
  auto& bits = core->table->integers(slot)[peach_scene::kPaintBits];
  const size_t count = gradientLayerCount(slot);
  if (count || backgroundClip(slot) != BackgroundBox::Border || backgroundHasLocalAttachment(slot)) {
    bits |= peach_scene::kPaintGradient;
    peach_scene_build_gradient(slot, slot, core->active->device.dark);
  } else {
    bits &= ~peach_scene::kPaintGradient;
  }
  if (entry.field == PEACH_FIELD_experimental_backgroundImage) {
    auto& background = gradientPainter(slot);
    if (background) bindPaintResources(core, slot, core->painter->backgroundResources,
        count, backgroundImageUrl, background->images, &background->vectors);
  }
  const auto& background = gradientPainter(slot);
  if (background && background->hasTextClip) core->painter->textClips[slot] = -1;
  else if (!core->painter->textClips.empty()) core->painter->textClips.erase(slot);
  paintStyleFill(core, slot);
}
static void appendLayerTiles(std::vector<double>& paint, const peach_style_store::GradientTilePlan& tiles,
    double width, double height) {
  paint.insert(paint.end(), {tiles.firstX / width, tiles.firstY / height,
      tiles.tileW / width, tiles.tileH / height, double(tiles.countX), double(tiles.countY),
      tiles.stepX / width, tiles.stepY / height});
}
static bool appendLayerGradient(std::vector<double>& paint, const peach_style_store::GradientPaint& gradient,
    double width, double height, const peach_style_store::GradientTilePlan* tiles,
    int kind, std::span<const double> prefix = {},
    std::span<const double> insets = {}, bool luminance = false) {
  const bool radial = gradient.type == peach_style_store::kGradRadial;
  const bool conic = gradient.type == peach_style_store::kGradSweep && gradient.hasCssAngle;
  if ((!radial && !conic && gradient.type != peach_style_store::kGradLinear) || gradient.locations.empty()) return false;
  const double tileW = tiles ? tiles->tileW : width, tileH = tiles ? tiles->tileH : height;
  std::array<double, 4> points;
  if (radial) {
    const auto [cx, cy, rx, ry] = peach_style_store::gradientRadialGeometry(gradient, tileW, tileH);
    if (!(rx > 0 && ry > 0)) return false;
    points = {cx, cy, cx + rx, cy + ry};
  } else if (conic) {
    const double cx = peach_style_store::gradientCenterOffset(gradient.cx, gradient.cxUnit, tileW);
    const double cy = peach_style_store::gradientCenterOffset(gradient.cy, gradient.cyUnit, tileH);
    points = {cx, cy, cx, cy - tileH / 2};
  } else points = peach_style_store::gradientLinearPoints(gradient, tileW, tileH);
  paint.insert(paint.end(), {double(kind), double(5 + gradient.locations.size() * 5 + (radial || conic) +
      (tiles ? 8 : 0) + prefix.size() + insets.size())});
  if (!prefix.empty()) paint.insert(paint.end(), prefix.begin(), prefix.end());
  paint.insert(paint.end(), {points[0] / tileW, points[1] / tileH, points[2] / tileW, points[3] / tileH, double(gradient.locations.size())});
  for (size_t stop = 0; stop < gradient.locations.size(); ++stop) {
    paint.push_back(gradient.locations[stop]);
    const auto* color = gradient.rgba.data() + stop * 4;
    if (luminance) paint.insert(paint.end(), {0, 0, 0, color[3] * peach_paint::maskLuminance(color[0], color[1], color[2])});
    else paint.insert(paint.end(), color, color + 4);
  }
  if (radial || conic) paint.push_back(radial ? peach_composite::kGradientRadial : peach_composite::kGradientConic);
  if (tiles) appendLayerTiles(paint, *tiles, width, height);
  if (!insets.empty()) paint.insert(paint.end(), insets.begin(), insets.end());
  return true;
}
bool painterFilterFill(peach_core* core, int slot, std::vector<double>& paint) {
  float color[4];
  double shadow[6]{};
  if (!peach_paint::cssFilterSolidFill(slot, core->table->floats(slot) + peach_scene::kFill, color, shadow))
    return false;
  const bool castsShadow = shadow[5] > 0 && color[3] > 0;
  paint.insert(paint.end(), {peach_composite::kPaintFilterFillItem, castsShadow ? 10.0 : 4.0,
                            color[0], color[1], color[2], color[3]});
  if (castsShadow) {
    const auto scale = core->active->device.scale;
    paint.insert(paint.end(), {shadow[0] * scale, shadow[1] * scale, shadow[2], shadow[3], shadow[4], shadow[5]});
  }
  return true;
}
void painterGradientPaint(peach_core* core, int slot, std::vector<double>& paint) {
  const auto* geometry = core->table->doubles(slot);
  const double width = geometry[peach_scene::kWidth], height = geometry[peach_scene::kHeight];
  if (!(width > 0 && height > 0)) return;
  const int count = peach_gradient_layer_count(slot);
  const bool tiled = count > 1 || peach_style_store::gradientUsesPositionedBackground(slot);
  const auto* border = geometry + peach_scene::kBorderWidths;
  const auto scroll = peach_style_store::backgroundScroll(slot, width, height, geometry + peach_scene::kScrollX);
  const auto viewport = peach_style_store::fixedBackgroundViewport(slot, core->active->device.width, core->active->device.height);
  const auto& backgrounds = core->painter->backgroundResources;
  const auto images = backgrounds.find(slot);
  const auto blends = peach_style_store::backgroundBlendModes(slot);
  double content[4]{};
  if (peach_style_store::gradientHasBackgroundBoxes(slot)) peach_layout::contentInsets(slot, content, nullptr);
  for (int layer = count - 1; layer >= 0; --layer) {
    const auto* image = images == backgrounds.end() ? nullptr : resourceOf(core, images->second[layer]);
    if (image && image->state != Resource::loaded) continue;
    peach_style_store::GradientTilePlan tiles;
    if (tiled && (!peach_style_store::backgroundTilePlan(slot, layer, 0, 0, width, height, border,
        content, tiles, image ? image->width : 0, image ? image->height : 0, scroll,
        image && image->svg ? &image->svg->intrinsic : nullptr, viewport) ||
        tiles.countX <= 0 || tiles.countY <= 0)) continue;
    std::array<double, 4> relative{};
    std::span<const double> insets;
    double adjusted[4];
    if (const auto* edges = peach_style_store::backgroundLayerClip(
        slot, layer, width, height, border, content, scroll, adjusted)) {
      relative = peach_style_store::relativeBackgroundInsets(edges, width, height);
      insets = relative;
    }
    const auto clip = peach_style_store::backgroundClip(slot, layer);
    const auto mode = blends.empty() ? SkBlendMode::kSrcOver : blends[layer % blends.size()];
    const int flags = (peach_style_store::backgroundClipsText(clip) ? peach_composite::kPaintGlyphClipped : 0)
        | (peach_style_store::backgroundClipsBorderArea(clip) ? peach_composite::kPaintBorderAreaClipped : 0)
        | (mode == SkBlendMode::kSrcOver ? 0 : int(mode) << peach_composite::kPaintBlendShift);
    if (image) {
      if (!tiled) tiles = {width, height, 0, 1, width, 0, 1, height};
      const int filter = !image->svg && peach_style_store::visualPixelatedImages(slot)
          ? peach_composite::kPaintNearest : 0;
      paint.insert(paint.end(), {double(peach_composite::kPaintBackgroundImageItem | flags | filter),
          double(9 + insets.size()), double(image->id)});
      appendLayerTiles(paint, tiles, width, height);
      paint.insert(paint.end(), insets.begin(), insets.end());
    } else {
      const double tileW = tiled ? tiles.tileW : width, tileH = tiled ? tiles.tileH : height;
      const auto gradient = peach_style_store::gradientPaintForTile(slot, core->active->device.dark, layer, tileW, tileH);
      appendLayerGradient(paint, gradient, width, height, tiled ? &tiles : nullptr,
          peach_composite::kPaintGradientItem | flags, {}, insets);
    }
  }
}
bool painterBorderImagePaint(peach_core* core, int slot, std::vector<double>& paint) {
#if defined(__APPLE__) || defined(__ANDROID__)
  const auto image = peach_paint::cssBorderImagePosition(slot);
  if (image == peach_paint::cssBorderImages.end() || image->slot != slot) return false;
  const auto* d = core->table->doubles(slot);
  const auto* border = d + peach_scene::kBorderWidths;
  const double scale = core->active->device.scale;
  const double width = d[peach_scene::kWidth], height = d[peach_scene::kHeight];
  const bool generated = image->generated();
  peach_paint::resolveBorderImage(*image, width, height, border, scale);
  const auto* resource = resourceOf(core, image->resource);
  if (generated ? !image->image : !resource || resource->state != Resource::loaded ||
                                               !resource->width || !resource->height) return false;
  const double sourceWidth = generated ? image->sourceSize.width() : resource->width;
  const double sourceHeight = generated ? image->sourceSize.height() : resource->height;
  const auto item = generated ? peach_composite::kPaintGeneratedBorderImageItem :
      peach_composite::kPaintCssBorderImageItem |
          (peach_style_store::visualPixelatedImages(slot) ? peach_composite::kPaintNearest : 0);
  const size_t start = paint.size();
  paint.insert(paint.end(), {double(item), 0,
      border[0] * scale, border[1] * scale, border[2] * scale, border[3] * scale,
      generated ? double(slot) : double(resource->id), generated ? double(image->image->uniqueID()) : 0});
  image->pieces(sourceWidth, sourceHeight, SkRect::MakeWH(width, height),
      border, [&](const SkRect& source, const SkRect& dest, const auto& x, const auto& y) {
        paint.insert(paint.end(), {double(source.x()) / sourceWidth, double(source.y()) / sourceHeight,
          double(source.width()) / sourceWidth, double(source.height()) / sourceHeight,
          dest.x() * scale, dest.y() * scale, dest.width() * scale, dest.height() * scale,
          x.first / dest.width(), y.first / dest.height(), x.size / dest.width(), y.size / dest.height(),
          x.count, y.count, x.step / dest.width(), y.step / dest.height()});
      });
  paint[start + 1] = paint.size() - start - 2;
  return true;
#else
  return false;
#endif
}
#if defined(__APPLE__) || defined(__ANDROID__)
static void appendLayerPaintPath(std::vector<double>& paint, peach_composite::PaintKind kind,
                                 const SkPath& path, double scale) {
  using namespace peach_composite;
  const size_t start = paint.size();
  paint.insert(paint.end(), {double(kind), 0, double(path.getFillType() == SkPathFillType::kEvenOdd)});
  const auto command = [&](ClipPathVerb verb, const SkPoint* points) {
    paint.push_back(verb);
    for (int i = 0; i < kClipCoordinates[verb] / 2; ++i) {
      paint.push_back(points[i].x() * scale);
      paint.push_back(points[i].y() * scale);
    }
  };
  peach_paint::css_clip::visitPath(path, [&](SkPath::Verb verb, const SkPoint* points) {
    switch (verb) {
      case SkPath::kMove_Verb: command(kClipMove, points); break;
      case SkPath::kLine_Verb: command(kClipLine, points); break;
      case SkPath::kQuad_Verb: command(kClipQuad, points); break;
      case SkPath::kCubic_Verb: command(kClipCubic, points); break;
      case SkPath::kClose_Verb: command(kClipClose, points); break;
      default: break;
    }
  });
  paint[start + 1] = paint.size() - start - 2;
}
void painterBackgroundTextPaint(peach_core* core, int slot, std::vector<double>& paint) {
  const auto& background = peach_style_store::gradientPainter(slot);
  if (!background || !background->hasTextClip) return;
  const auto* scroll = core->table->doubles(slot) + peach_scene::kScrollX;
  appendLayerPaintPath(paint, peach_composite::kPaintBackgroundTextClipItem,
      background->textClip.makeOffset(-scroll[0], -scroll[1]), core->active->device.scale);
}
// a css inline box that wraps, one piece per line, rounded and closed where the box starts and
// ends. with border widths, only the ring they cover
static SkPath inlinePieces(peach_core* core, int slot, const double* border) {
  const auto* pieces = peach_layout::inlineFragments(slot);
  if (!pieces || pieces->size() < 2) return {};
  const double scale = core->active->device.scale;
  const auto snap = [scale](double value) { return float(std::round(value * scale) / scale); };
  const auto* r = core->table->doubles(slot) + peach_scene::kRadii;
  const bool rtl = peach_layout::rightToLeft(slot);
  SkPathBuilder path;
  for (size_t at = 0; at < pieces->size(); ++at) {
    const auto& piece = (*pieces)[at];
    const bool first = at == 0, last = at + 1 == pieces->size();
    const bool left = rtl ? last : first, right = rtl ? first : last;
    const float corners[4]{float(left ? r[0] : 0), float(right ? r[1] : 0), float(right ? r[2] : 0), float(left ? r[3] : 0)};
    const SkRect box = SkRect::MakeLTRB(snap(piece.x), snap(piece.y), snap(piece.x + piece.width), snap(piece.y + piece.height));
    SkVector radii[4];
    for (int corner = 0; corner < 4; ++corner) radii[corner] = {corners[corner], corners[corner]};
    SkRRect line;
    line.setRectRadii(box, radii);
    path.addRRect(line);
    if (!border) continue;
    const float widths[4]{float(border[0]), float(right ? border[1] : 0), float(border[2]), float(left ? border[3] : 0)};
    const SkRect inside = SkRect::MakeLTRB(box.fLeft + widths[3], box.fTop + widths[0], box.fRight - widths[1], box.fBottom - widths[2]);
    if (inside.isEmpty()) continue;
    for (int corner = 0; corner < 4; ++corner)
      radii[corner] = {std::max(0.f, corners[corner] - widths[corner == 0 || corner == 3 ? 3 : 1]),
                       std::max(0.f, corners[corner] - widths[corner < 2 ? 0 : 2])};
    line.setRectRadii(inside, radii);
    path.addRRect(line, SkPathDirection::kCCW);
  }
  return path.detach();
}
// its fill, so the box's frame never covers the text beside it
bool painterInlineFillClip(peach_core* core, int slot, std::vector<double>& paint) {
  const SkPath path = peach_layout::inlineBoxPainted(slot) ? inlinePieces(core, slot, nullptr) : SkPath();
  if (path.isEmpty()) return false;
  appendLayerPaintPath(paint, peach_composite::kPaintBackgroundTextClipItem, path, core->active->device.scale);
  return true;
}
// its solid border in one color. other borders still go around the whole box
bool painterInlineBorder(peach_core* core, int slot, std::vector<double>& paint) {
  using namespace peach_scene;
  if (core->table->slot(slot).kind == PEACH_NODE_TEXT ||
      ((core->table->integers(slot)[kPaintBits] >> kPaintBorderStyleShift) & kPaintBorderStyleMask)) return false;
  const auto* widths = core->table->doubles(slot) + kBorderWidths;
  const auto* colors = core->table->floats(slot) + kBorderColors;
  const float* color = nullptr;
  for (int side = 0; side < 4; ++side) {
    if (widths[side] <= 0) continue;
    const float* own = colors + side * 4;
    if (color && !std::equal(own, own + 4, color)) return false;
    color = own;
  }
  if (!color) return false;
  const SkPath path = inlinePieces(core, slot, widths);
  if (path.isEmpty()) return false;
#if defined(__ANDROID__)
  // PeachBackground.java draws the path itself
  const size_t at = paint.size();
  appendLayerPaintPath(paint, peach_composite::PaintKind(peach_composite::kPaintBorderItem | peach_composite::kPaintGlyphClipped),
      path, core->active->device.scale);
  paint[at + 1] += 4;
  paint.insert(paint.begin() + at + 2, color, color + 4);
#else
  appendLayerPaintPath(paint, peach_composite::kPaintBackgroundTextClipItem, path, core->active->device.scale);
  paint.insert(paint.end(), {double(peach_composite::kPaintFillItem | peach_composite::kPaintGlyphClipped), 4,
      color[0], color[1], color[2], color[3]});
#endif
  return true;
}
void painterLayerMasks(peach_core* core, int slot, std::vector<double>& paint) {
#if defined(__APPLE__) || defined(__ANDROID__)
  namespace clip = peach_paint::css_clip;
  using namespace peach_composite;
  const auto* lanes = core->table->doubles(slot);
  const float width = lanes[peach_scene::kWidth], height = lanes[peach_scene::kHeight];
  const double scale = core->active->device.scale;
  const auto append = [&](const SkPath& path) { appendLayerPaintPath(paint, kPaintClipPathItem, path, scale); };
  if (auto* shape = clip::parsedShape(slot)) {
    if (shape->legacy) {
      const auto rect = clip::legacyRect(*shape, width, height);
      append(rect.isEmpty() ? SkPath() : SkPath::Rect(rect));
    }
    if (shape->type != 'n') append(clip::resolve(*shape, slot, width, height, lanes + peach_scene::kRadii));
  }
  namespace style = peach_style_store;
  if (!peach_paint::nodeFacts(slot).gradientMask || width <= 0 || height <= 0) return;
  const size_t first = paint.size();
  const auto raster = [&] {
    paint.resize(first);
    paint.insert(paint.end(), {kPaintRasterMaskItem, 2, double(slot), lanes[peach_scene::kSelfGen]});
  };
#if !defined(SK_BUILD_FOR_IOS) && !defined(__ANDROID__)
  return raster();
#endif
  const auto& resources = core->painter->maskResources;
  const auto images = resources.find(slot);
#if defined(__ANDROID__)
  if (images != resources.end()) return raster();
#endif
  const size_t count = style::gradientMaskCount(slot);
  double content[4]{}, border[4]{};
  bool readInsets = false;
  const auto box = [&](int geometry) {
    if (geometry && !readInsets) {
      peach_layout::contentInsets(slot, content, border);
      readInsets = true;
    }
    const auto* edges = geometry == 1 ? border : content;
    return geometry ? SkRect::MakeLTRB(edges[3], edges[0], width - edges[1], height - edges[2]) : SkRect::MakeWH(width, height);
  };
  for (size_t i = count; i-- > 0;) {
    const auto options = style::gradientMaskOptions(slot, i);
    const int op = i + 1 == count ? 0 : options.composite;
    if (options.clip == 3 || op == 1 || op == 3) {
      raster();
      return;
    }
    const auto origin = box(options.origin), maskClip = box(options.clip);
    const auto* image = images == resources.end() ? nullptr : resourceOf(core, images->second[i]);
    if (image && image->svg && image->svg->hasMaskSource) {
      raster();
      return;
    }
    const bool luminance = options.mode == style::MaskMode::Luminance;
    style::GradientTilePlan tiles;
    if (maskClip.isEmpty() || (image && image->state != Resource::loaded) ||
        !style::gradientTilePlan(slot, i, maskClip.left(), maskClip.top(), maskClip.width(), maskClip.height(),
            origin.left() - maskClip.left(), origin.top() - maskClip.top(), maskClip.right() - origin.right(),
            maskClip.bottom() - origin.bottom(), tiles, true, image ? image->width : 0, image ? image->height : 0)) {
      paint.insert(paint.end(), {kPaintGradientMaskItem, 1, double(op)});
      continue;
    }
#if defined(__ANDROID__)
    // compose view-sized shaders directly. a tiled mask would require a draw per tile.
    if (maskClip != SkRect::MakeWH(width, height) || tiles.firstX != 0 || tiles.firstY != 0 ||
        tiles.tileW != width || tiles.tileH != height) return raster();
#endif
    const double prefix[]{double(op), maskClip.left() * scale, maskClip.top() * scale,
        maskClip.width() * scale, maskClip.height() * scale};
    if (image) {
      paint.insert(paint.end(), {kPaintImageMaskItem, 15});
      paint.insert(paint.end(), std::begin(prefix), std::end(prefix));
      paint.insert(paint.end(), {double(luminance), double(image->id)});
      appendLayerTiles(paint, tiles, width, height);
      continue;
    }
    const auto gradient = style::gradientPaintForTile(slot, false, i, tiles.tileW, tiles.tileH, true);
    if (gradient.locations.empty()) {
      paint.insert(paint.end(), {kPaintGradientMaskItem, 1, double(op)});
      continue;
    }
    if (!appendLayerGradient(paint, gradient, width, height, &tiles, kPaintGradientMaskItem,
        prefix, {}, luminance)) {
      raster();
      return;
    }
  }
#endif
}
#endif
// an inline box paints its fill and border on each of its lines
void painterBox(peach_core* core, int slot) {
#if defined(SK_BUILD_FOR_IOS)
  if (core->painter->uiKit && !peach_layout::usesCssLayout(slot) && !peach_layout::inBlockFlow(slot)) return;
#endif
  const auto* pieces = peach_layout::inlineFragments(slot);
  if (!pieces) {
    peach_scene_set_inline_fragments(slot, nullptr, 0);
    return;
  }
  std::vector<double> rects;
  rects.reserve(pieces->size() * 4);
  for (const auto& piece : *pieces) rects.insert(rects.end(), {piece.x, piece.y, piece.width, piece.height});
  peach_scene_set_inline_fragments(slot, rects.data(), static_cast<int>(pieces->size()));
}
// the utf-16 units, as SkParagraph indexes its text, before a utf-8 byte offset
size_t utf16Units(const peach_text_record& record, size_t offset) {
  size_t units = 0;
  for (size_t at = 0; at < offset; ++at) {
    const unsigned char byte = record.utf8[at];
    units += (byte & 0xc0) != 0x80;
    units += byte >= 0xf0;
  }
  return units;
}

// the utf-8 offset of the character whose line fragment holds a point in the
// content box, as RCTTextLayoutManager finds a touch's character
bool painterTextHit(peach_core* core, int slot, double x, double y, size_t* offset) {
  auto& paragraphs = core->painter->paragraphs;
  const auto* record = textRecord(core, slot);
  if (!record || slot >= static_cast<int>(paragraphs.size()) || !paragraphs[slot]) return false;
  auto& paragraph = *paragraphs[slot];
  const auto position = paragraph.getGlyphPositionAtCoordinate(x, y);
  const int index = position.position - (position.affinity == Affinity::kUpstream && position.position > 0);
  bool inside = false;
  for (const auto& box : paragraph.getRectsForRange(index, index + 1, RectHeightStyle::kMax, RectWidthStyle::kTight))
    inside = inside || box.rect.contains(x, y);
  if (!inside) return false;
  size_t units = 0, at = 0;
  while (at < record->len && units < static_cast<size_t>(index)) {
    const unsigned char byte = record->utf8[at];
    const size_t length = byte < 0x80 ? 1 : byte < 0xe0 ? 2 : byte < 0xf0 ? 3 : 4;
    units += length == 4 ? 2 : 1;
    at += length;
  }
  *offset = at;
  return true;
}
size_t painterTextRects(peach_core* core, int slot, size_t start, size_t end, peach_rect* out, size_t cap) {
  if (peach_layout::inBlockFlow(slot)) {
    size_t count = 0;
    for (const auto& box : inlineSelectionBoxes(core, slot)) {
      if (box.start >= end || box.end <= start) continue;
      if (count < cap) out[count] = {box.rect.x(), box.rect.y(), box.rect.width(), box.rect.height()};
      ++count;
    }
    return count;
  }
  auto& paragraphs = core->painter->paragraphs;
  const auto* record = textRecord(core, slot);
  if (!record || slot >= static_cast<int>(paragraphs.size()) || !paragraphs[slot]) return 0;
  const auto boxes = paragraphs[slot]->getRectsForRange(utf16Units(*record, start), utf16Units(*record, end),
      RectHeightStyle::kMax, RectWidthStyle::kTight);
  for (size_t index = 0; index < std::min(boxes.size(), cap); ++index) {
    const SkRect& rect = boxes[index].rect;
    out[index] = {rect.left(), rect.top(), rect.width(), rect.height()};
  }
  return boxes.size();
}

bool painterInlineCaret(peach_core* core, int slot, double x, double y, size_t* offset) {
  // the nearest line first, then the nearest edge on it
  std::pair<double, double> nearest{INFINITY, INFINITY};
  for (const auto& box : inlineSelectionBoxes(core, slot)) {
    const auto& rect = box.rect;
    const double dy = std::abs(y - std::clamp<double>(y, rect.top(), rect.bottom()));
    for (const bool right : {false, true}) {
      const std::pair distance{dy, std::abs(x - (right ? rect.right() : rect.left()))};
      if (distance >= nearest) continue;
      nearest = distance;
      *offset = right != box.rtl ? box.end : box.start;
    }
  }
  return std::isfinite(nearest.first);
}

static void keepPaintImage(peach_core* core, peach_resource id, sk_sp<SkImage> image) {
  auto& images = core->painter->images;
  const auto existing = std::find_if(images.begin(), images.end(),
      [&](const auto& entry) { return entry.first == id; });
  if (existing == images.end()) images.emplace_back(id, std::move(image));
  else existing->second = std::move(image);
}

void painterImage(peach_core* core, int slot) {
  auto& images = core->painter->images;
  ImageDraw draw;
  const bool placed = imageDraw(core, slot, draw);
  const auto found = std::find_if(images.begin(), images.end(), [&](const auto& entry) { return entry.first == draw.image; });
  const SkImage* image = placed && found != images.end() ? found->second.get() : nullptr;
  if (placed && !image) {
    const auto* resource = resourceOf(core, draw.image);
    if (resource && resource->svg) {
      const auto size = SkSize::Make(resource->width, resource->height);
#if defined(SK_BUILD_FOR_IOS) || defined(__ANDROID__)
      // the platform view has its own raster. only a core-drawn effect needs another.
      auto shown = resource->svg->raster(size, 1, true);
#else
      auto shown = resource->svg->raster(size, 1);
#endif
      image = shown.get();
      if (shown) keepPaintImage(core, resource->id, std::move(shown));
    }
  }
#if defined(PEACH_CORE_GPU)
  // a gpu layer's texture fills the node's box, as a CAMetalLayer's contents
  // fill its bounds
  const auto& layers = surfacePaint(core).layers;
  if (!placed && static_cast<size_t>(slot) < layers.size() && layers[slot]) {
    image = peach_core_gpu::front(*layers[slot]);
    const auto* d = core->table->doubles(slot);
    draw.place = draw.clip = {0, 0, d[peach_scene::kWidth], d[peach_scene::kHeight]};
    if (image) {
      draw.imageWidth = image->width();
      draw.imageHeight = image->height();
    }
  }
#endif
  const auto& place = draw.place;
  const auto* d = core->table->doubles(slot);
  const auto& clip = draw.clip;
  const double pad[4] = {clip.x, clip.y, d[peach_scene::kWidth] - clip.x - clip.width,
                         d[peach_scene::kHeight] - clip.y - clip.height};
  auto record = peach_image_paint::placedRecord(const_cast<SkImage*>(image), pad,
      SkRect::MakeWH(static_cast<float>(draw.imageWidth), static_cast<float>(draw.imageHeight)),
      place.x - clip.x, place.y - clip.y, place.width, place.height, draw.repeat != 0, draw.tint, draw.alpha);
  if (draw.pixelated)
    record.lanes[peach_image_paint::kSampling] = peach_image_paint::kSampleNearest;
  else if (peach_layout::usesCssLayout(slot))
    record.lanes[peach_image_paint::kSampling] = peach_image_paint::kSampleLinear;
  peach_scene_store_image(slot, std::move(record));
}
static void installPaintImage(peach_core* core, peach_resource id, sk_sp<SkImage> image) {
  for (const auto& [slot, handles] : core->painter->maskResources) {
    if (std::find(handles.begin(), handles.end(), id) == handles.end()) continue;
    const SurfaceScope scope(core, core->table->slot(slot).surface);
    auto& mask = *peach_style_store::gradientMaskPainter(slot);
    for (size_t i = 0; i < handles.size(); ++i)
      if (handles[i] == id) mask.images[i] = image;
    mask.valid = false;
    peach_paint::retainedChanged(slot);
    paintChanged(core, slot);
#if defined(__APPLE__) || defined(__ANDROID__)
    layersChanged(core, slot);
#endif
  }
  for (const auto& [slot, handles] : core->painter->backgroundResources) {
    if (std::find(handles.begin(), handles.end(), id) == handles.end()) continue;
    const SurfaceScope scope(core, core->table->slot(slot).surface);
    auto& images = peach_style_store::gradientPainter(slot)->images;
    const auto* resource = resourceOf(core, id);
    if (resource && resource->svg) continue;
    for (size_t i = 0; i < handles.size(); ++i)
      if (handles[i] == id) images[i] = image;
    peach_paint::retainedChanged(slot);
#if defined(__APPLE__)
    if (!peach_style_store::backgroundBlendModes(slot).empty()) {
      paintChanged(core, slot);
      layersChanged(core, slot);
    }
#endif
  }
  for (auto& border : peach_paint::cssBorderImages) {
    if (border.resource != id || border.vector) continue;
    border.image = image;
    peach_paint::retainedChanged(border.slot);
  }
  keepPaintImage(core, id, std::move(image));
}

#if defined(__APPLE__)
std::optional<bool> painterPaintImageReady(peach_core* core, peach_resource id) {
  const auto& images = core->painter->images;
  const auto found = std::find_if(images.begin(), images.end(),
      [id](const auto& image) { return image.first == id; });
  if (found == images.end()) return std::nullopt;
  return bool(found->second);
}

std::vector<peach_resource> painterMissingPaintImages(peach_core* core, int slot, bool background) {
  std::vector<peach_resource> missing;
  const auto& resources = background ? core->painter->backgroundResources : core->painter->maskResources;
  const auto found = resources.find(slot);
  if (found == resources.end()) return missing;
  for (const auto id : found->second) {
    const auto* resource = resourceOf(core, id);
    if (resource && (!resource->svg || (!background && !resource->svg->hasMaskSource)) &&
        resource->state == Resource::loaded &&
        !painterPaintImageReady(core, id).has_value())
      missing.push_back(id);
  }
  return missing;
}

void painterInstallPaintImage(peach_core* core, peach_resource id, sk_sp<SkImage> image) {
  const auto* resource = resourceOf(core, id);
  if (!resource || painterPaintImageReady(core, id).has_value()) return;
  const bool ready = bool(image);
  installPaintImage(core, id, std::move(image));
  if (!ready || !resource->users) return;
  for (int slot = 0; slot < capacity(core); ++slot) {
    if (!live(core, slot) || core->table->slot(slot).kind != PEACH_NODE_IMAGE ||
        imageShown(core, slot) != id) continue;
    painterImage(core, slot);
    paintChanged(core, slot);
    layersChanged(core, slot);
  }
}
#endif

namespace {

class HostRasterImage final : public SkImageGenerator {
 public:
  HostRasterImage(const SkImageInfo& info, ReadImagePixels read)
      : SkImageGenerator(info), read_(std::move(read)) {}

 private:
  bool onGetPixels(const SkImageInfo& info, void* pixels, size_t stride, const Options&) override {
    const auto& source = getInfo();
    if (info.dimensions() != source.dimensions()) return false;
    if (info == source) {
      read_(static_cast<uint8_t*>(pixels), stride);
      return true;
    }
    const auto data = SkData::MakeUninitialized(source.computeMinByteSize());
    if (!data) return false;
    read_(static_cast<uint8_t*>(data->writable_data()), source.minRowBytes());
    return SkPixmap(source, data->data(), source.minRowBytes()).readPixels(info, pixels, stride);
  }

  ReadImagePixels read_;
};

}  // namespace

peach_status painterDecoded(peach_core* core, const Resource& resource, const uint8_t* rgba,
    size_t len, ReadImagePixels read) {
  const auto input = SkImageInfo::Make(static_cast<int>(resource.width), static_cast<int>(resource.height),
      kRGBA_8888_SkColorType, kUnpremul_SkAlphaType, SkColorSpace::MakeSRGB());
  const auto info = input.makeAlphaType(kPremul_SkAlphaType);
  if (read) {
    auto image = SkImages::DeferredFromGenerator(std::make_unique<HostRasterImage>(info, std::move(read)));
    if (!image) return PEACH_E_NO_MEMORY;
    installPaintImage(core, resource.id, std::move(image));
    return PEACH_OK;
  }
  if (!rgba || len != input.computeMinByteSize()) return PEACH_E_INVALID;
  auto pixels = SkData::MakeUninitialized(len);
  if (!pixels) return PEACH_E_NO_MEMORY;
  if (!SkPixmap(input, rgba, input.minRowBytes()).readPixels(info, pixels->writable_data(), info.minRowBytes()))
    return PEACH_E_INVALID;
  auto image = SkImages::RasterFromData(info, std::move(pixels), info.minRowBytes());
  if (!image) return PEACH_E_NO_MEMORY;
  installPaintImage(core, resource.id, std::move(image));
  return PEACH_OK;
}
std::shared_ptr<peach_paint::SvgImage> decodeSvg(const uint8_t* bytes, size_t length, std::string_view url) {
  size_t first = length >= 3 && bytes[0] == 0xef && bytes[1] == 0xbb && bytes[2] == 0xbf ? 3 : 0;
  while (first < length && (bytes[first] == ' ' || bytes[first] == '\t' ||
      bytes[first] == '\r' || bytes[first] == '\n')) ++first;
  if (first == length || bytes[first] != '<') return {};
  return ImageSvg::decode(bytes, length, url);
}
peach_status painterEncoded(peach_core* core, Resource& resource, const uint8_t* bytes, size_t length) {
  if (!resource.svg) resource.svg = decodeSvg(bytes, length, resource.url);
  if (!resource.svg) {
#if defined(__ANDROID__) || defined(_WIN32)
    auto image = SkImages::DeferredFromEncodedData(SkData::MakeWithCopy(bytes, length));
    if (image) {
      resource.width = image->width();
      resource.height = image->height();
      installPaintImage(core, resource.id, std::move(image));
      return PEACH_OK;
    }
#endif
    return PEACH_E_INVALID;
  }
  const auto size = resource.svg->size();
  resource.width = size.width();
  resource.height = size.height();
  return PEACH_OK;
}
sk_sp<SkImage> painterSvgRaster(peach_core* core, peach_resource id, SkSize viewport, double scale) {
  auto* resource = resourceOf(core, id);
  if (!resource || !resource->svg) return {};
  if (viewport == SkSize{}) viewport = SkSize::Make(resource->width, resource->height);
  return resource->svg->raster(viewport, scale);
}
void painterResourceSettled(peach_core* core, peach_resource id) {
  const auto* source = resourceOf(core, id);
  for (const auto& [slot, handles] : core->painter->maskResources) {
    if (std::find(handles.begin(), handles.end(), id) == handles.end()) continue;
    const SurfaceScope scope(core, core->table->slot(slot).surface);
    if (source && source->svg) {
      auto& mask = *peach_style_store::gradientMaskPainter(slot);
      if (source->svg->hasMaskSource) {
        mask.vectors.resize(handles.size());
        for (size_t i = 0; i < handles.size(); ++i)
          if (handles[i] == id) mask.vectors[i] = source->svg;
      } else if (auto raster = source->svg->raster(source->svg->size(), 1)) {
        mask.images.resize(handles.size());
        for (size_t i = 0; i < handles.size(); ++i)
          if (handles[i] == id) mask.images[i] = raster;
      }
      mask.valid = false;
      peach_paint::retainedChanged(slot);
    }
    paintChanged(core, slot);
#if defined(__APPLE__) || defined(__ANDROID__)
    layersChanged(core, slot);
#endif
  }
  for (const auto& [slot, handles] : core->painter->backgroundResources) {
    if (std::find(handles.begin(), handles.end(), id) == handles.end()) continue;
    const SurfaceScope scope(core, core->table->slot(slot).surface);
    const auto* resource = resourceOf(core, id);
    if (resource && resource->svg) {
      auto& vectors = peach_style_store::gradientPainter(slot)->vectors;
      vectors.resize(handles.size());
      for (size_t layer = 0; layer < handles.size(); ++layer)
        if (handles[layer] == id) vectors[layer] = resource->svg;
      peach_paint::retainedChanged(slot);
    }
    paintChanged(core, slot);
    layersChanged(core, slot);
  }
  for (auto& border : peach_paint::cssBorderImages) {
    if (border.resource != id) continue;
    const SurfaceScope scope(core, core->table->slot(border.slot).surface);
    const auto* resource = resourceOf(core, id);
    if (resource && resource->svg) {
      border.vector = resource->svg;
      peach_paint::retainedChanged(border.slot);
    }
    paintChanged(core, border.slot);
    layersChanged(core, border.slot);
  }
}
void painterDropped(peach_core* core, peach_resource id) {
  auto& images = core->painter->images;
  std::erase_if(images, [&](const auto& entry) { return entry.first == id; });
}
bool painterReady(peach_core* core) {
  return surfaceFonts(core) || core->active->textNodes.empty();
}
bool painterViewTransitionActive(const peach_core* core) {
  const auto found = core->painter->surfaces.find(core->active->surface);
  return found != core->painter->surfaces.end() && found->second.viewTransition &&
      found->second.viewTransition->running(core->active->time);
}
static sk_sp<SkData> cssFontFile(const CssFontSource& source) {
#if defined(__ANDROID__)
  // a release sheet names the font's file in the package instead of holding its bytes
  constexpr std::string_view prefix = "one-asset:";
  const std::string_view text(reinterpret_cast<const char*>(source.bytes.data()), source.bytes.size());
  if (text.starts_with(prefix)) return androidAsset("one-native-assets/" + std::string(text.substr(prefix.size())));
#endif
  return peach_paint::cssFontData(source);
}
static sk_sp<SkFontMgr> fontDecoder(Painter& painter) {
#if defined(SK_BUILD_FOR_MAC) || defined(SK_BUILD_FOR_IOS) || defined(__ANDROID__) || defined(SK_BUILD_FOR_WIN) || defined(__linux__)
  if (painter.platformFonts) return painter.platformFonts;
#endif
  if (!painter.customFonts) painter.customFonts = SkFontMgr_New_Custom_Empty();
  return painter.customFonts;
}
bool painterCssFonts(peach_core* core, std::span<const CssFontSource> sources) {
  auto& painter = *core->painter;
  auto& surface = surfacePaint(core);
  std::vector<SurfacePaint::CssFontId> order;
  order.reserve(sources.size());
  for (const auto& source : sources) order.emplace_back(source.sheet, source.index);
  if (order == surface.cssFontOrder) return false;
  surface.cssFontOrder = std::move(order);
  const auto manager = fontDecoder(painter);
  decltype(surface.cssFaces) faces;
  for (size_t i = sources.size(); i > 0; --i) {
    const auto& source = sources[i - 1];
    const auto& id = surface.cssFontOrder[i - 1];
    const auto known = surface.cssFaces.find(id);
    auto face = known != surface.cssFaces.end() ? known->second.typeface :
        manager->makeFromData(cssFontFile(source));
    faces.emplace(id, SurfacePaint::CssFace{SkString(source.family.data(), source.family.size()), std::move(face)});
  }
  surface.cssFaces = std::move(faces);
  surface.fonts = sources.empty() ? nullptr : makeFonts(painter, &surface);
  ++painter.generation;
  for (int slot = 0; slot < capacity(core); ++slot)
    if (surfaceOwns(core, slot) && live(core, slot)) peach_layout::inlineContentChanged(slot);
  return true;
}

sk_sp<SkFontMgr> painterAppFonts(peach_core* core) {
  auto& painter = *core->painter;
  if (painter.appFontsGeneration != painter.generation) {
    auto fonts = sk_make_sp<AppFonts>();
    for (const auto& [id, surface] : painter.surfaces) registerSurfaceFaces(surface, *fonts);
    registerRuntimeFaces(painter, *fonts);
    if (painter.catalog) painter.catalog->registerFaces(*fonts);
    painter.appFonts = std::move(fonts);
    painter.appFontsGeneration = painter.generation;
  }
  return painter.appFonts;
}

bool painterCompositesScroll(peach_core* core) {
#if defined(PEACH_CORE_GPU)
  const auto& painter = surfacePaint(core);
  return painter.gpu && painter.compositedHostScroll && !painter.forwardsLayers;
#else
  return false;
#endif
}

#if defined(PEACH_CORE_GPU)
void painterScrollMoved(peach_core* core, int slot) {
  auto& painter = surfacePaint(core);
  if (!painter.gpu) return;
  const auto node = core->table->handle(slot);
  painter.scrollMoves.add(node, core->paintGen, core->boundsGen);
  // the react native host mounts paths below the scroll view that moves them.
  const bool hosted = core->active->hostScroll && !core->active->hostCssScroll &&
      core->table->slot(slot).kind == PEACH_NODE_SCROLL;
  painter.mountScrollMoves.add(hosted ? 0 : node, core->paintGen, core->boundsGen);
}
#endif

static peach_render::SurfaceRendered renderWithInlineText(peach_core* core, peach_render::SurfaceRender& frame) {
  frame.paintStamp = core->paintGen * 2 + (core->active->device.dark != 0);
  frame.layoutVersion = core->boundsGen;
  frame.fontGeneration = 1;
  frame.fonts = peach::pointerLane(surfaceFonts(core).get());
  frame.deviceScale = frame.dpr;
#if defined(SK_BUILD_FOR_IOS) || defined(SK_BUILD_FOR_MAC) || defined(__ANDROID__)
  // native hosts draw inline glyphs directly. only record the text this raster visits.
  const peach_paint::CssRasterPictureSource pictures{core, [](void* context, int slot) {
    auto* core = static_cast<peach_core*>(context);
    if (!live(core, slot) || core->table->slot(slot).kind != PEACH_NODE_TEXT ||
        !peach_layout::inBlockFlow(slot)) return false;
    recordInlineGlyphs(core, slot);
    if (core->painter->nativeInlineGlyphs) core->painter->capturedInlineText.insert(slot);
    return true;
  }};
  const auto* previous = std::exchange(peach_paint::cssRasterPictures, &pictures);
  const auto rendered = peach_render::renderSurface(frame);
  peach_paint::cssRasterPictures = previous;
  return rendered;
#else
  return peach_render::renderSurface(frame);
#endif
}

peach_status painterFrame(peach_core* core, double time) {
  const auto targetStatus = rasterTarget(core);
  if (targetStatus != PEACH_OK) return targetStatus;
  auto& painter = surfacePaint(core);
  const bool transition = painter.viewTransition && painter.viewTransition->visible(time);
  if (!transition) painter.viewTransition.reset();
  const bool restoreDocument = std::exchange(painter.viewTransitionPainted, false);
#if defined(PEACH_CORE_GPU)
  uint32_t previousScrollParent = 0, nextScrollParent = 0;
  const auto scrollExclusionChanged = [&](uint32_t backing) {
    return backing == previousScrollParent || backing == nextScrollParent;
  };
  bool recordScroll = false;
  bool createScrollViewport = false;
  std::shared_ptr<const std::vector<int32_t>> scrollExcludedSlots;
  if (painter.gpu) {
    for (auto it = painter.contents.begin(); it != painter.contents.end();) {
      if (slotOf(core, it->second.node) >= 0) {
        ++it;
        continue;
      }
      peach_core_gpu::drop(*painter.gpu, it->first);
      if (it->second.damage >= 0) peach_damage_dispose(it->second.damage);
      painter.contentOwners.erase(it->second.node);
      it = painter.contents.erase(it);
      painter.frameRevision = -1;
      ++painter.contentsRevision;
    }
    if (painter.exclusionsRevision != painter.contentsRevision) {
      auto slots = std::make_shared<std::vector<int32_t>>();
      slots->reserve(painter.contents.size());
      for (const auto& [id, content] : painter.contents)
        slots->push_back(slotOf(core, content.node));
      std::sort(slots->begin(), slots->end());
      painter.exclusions = std::move(slots);
      painter.exclusionsRevision = painter.contentsRevision;
    }
  }
  const auto& excludedSlots = painter.exclusions;
  const bool rootsChanged = painter.paintedContentsRevision != painter.contentsRevision;
  const auto readsExternalExclusions = [&](int slot) {
    return rootsChanged && (peach_paint_node_flags(slot) & peach_paint::kNodeExternalPaint);
  };
  auto& writes = core->active->backingWrites;
  const bool observeWrites = painter.gpu && painter.forwardsLayers && !painter.contents.empty() &&
      core->active->hostScroll && !core->active->hostCssScroll;
  const double sampledPaint = core->paintGen, sampledBounds = core->boundsGen;
  // narrow invalidation only when the writes account for both scene clocks.
  const bool scoped = observeWrites && writes.recording && writes.scrolls &&
      !rootsChanged && !transition && !restoreDocument && painter.frameRevision >= 0 &&
      writes.topology == core->topologyRevision &&
      painter.frameRevision + writes.paints == sampledPaint &&
      painter.frameBounds + writes.scrolls == sampledBounds;
  std::unordered_set<uint32_t> dirtyOwners;
  if (scoped) {
    for (int slot : writes.slots) {
      dirtyOwners.insert(backingOwner(core, painter, slot, false));
      dirtyOwners.insert(backingOwner(core, painter, slot, true));
    }
  }
  writes.slots.clear();
  writes.paints = writes.scrolls = 0;
  writes.recording = false;
  const auto keepsBacking = [&](uint32_t id, int slot) {
    return scoped && sampledPaint == core->paintGen && sampledBounds == core->boundsGen &&
        (!recordScroll || painter.scroll->parent != id) &&
        !dirtyOwners.contains(id) && !(peach_paint_node_flags(slot) & peach_paint::kNodeExternalPaint);
  };
#endif
#if defined(PEACH_CORE_GPU)
  const bool compositedScroll = painter.compositedHostScroll && !painter.forwardsLayers;
  // a surface that presents its own frames keeps what it painted
  const bool loops = !compositedScroll && !painter.forwardsLayers;
#endif
  const auto paint = [&](uint32_t backing, int root, bool self, int damage, int width, int height,
                         bool exclusionsChanged = false) {
    auto* clock = peach_scene_bookkeeping_clock();
    clock[0] = core->paintGen;
    clock[1] = core->boundsGen;
    SkSurface* target = painter.target.get();
#if defined(PEACH_CORE_GPU)
    if (painter.gpu) {
      target = peach_core_gpu::begin(*painter.gpu, backing, width, height, painter.target->props());
      if (!target) return fail(core, PEACH_E_HOST, "gpu surface unavailable");
    }
#endif
    if (!self && transition) {
      auto* canvas = target->getCanvas();
      canvas->clear(SK_ColorTRANSPARENT);
      painter.viewTransition->paint(*canvas, time);
      painter.viewTransitionPainted = true;
#if defined(PEACH_CORE_GPU)
      if (painter.gpu) peach_core_gpu::publish(*painter.gpu, backing, true);
#endif
      return PEACH_OK;
    }
    peach_render::SurfaceRender frame;
    frame.canvas = target->getCanvas();
    frame.surface = target;
    frame.root = root;
    frame.damageId = damage;
    frame.physicalWidth = target->width();
    frame.physicalHeight = target->height();
    frame.dpr = core->active->device.scale;
    frame.frameMs = frame.epoch = time;
    frame.paintSelf = self;
    frame.forceFull = exclusionsChanged || (!self && restoreDocument);
    if (self) {
      const auto* geometry = core->table->doubles(root);
      frame.childX = -geometry[peach_scene::kX];
      frame.childY = -geometry[peach_scene::kY];
    }
#if defined(PEACH_CORE_GPU)
    if (const auto content = painter.contents.find(backing); content != painter.contents.end() && content->second.margin) {
      frame.childX += content->second.margin;
      frame.childY += content->second.margin;
      // damage is measured from the box, not from the room around it
      frame.forceFull = true;
    }
    if (painter.gpu) {
      const bool window = backing == peach_core_gpu::kScrollBacking;
      const auto* scroll = painter.scroll ? &*painter.scroll : nullptr;
      const auto* foreground = scroll && scroll->viewport.foreground ? &*scroll->viewport.foreground : nullptr;
      const int scrollRoot = scroll ? slotOf(core, scroll->node) : -1;
      if (window) {
        // what a loop holds is painted at several origins. a baseline on a half pixel rounds the same at each with
        // this much past it, more than float error and less than a color level of an edge
        const double tie = loops ? 0x1p-10 : 0;
        frame.childX = (tie - scroll->x) / frame.dpr;
        frame.childY = (tie - scroll->y) / frame.dpr;
        std::copy(scroll->viewport.clear.begin(), scroll->viewport.clear.end(), frame.clear);
      } else if (backing == kScrollForeground) {
        frame.childX = foreground->parentX - foreground->x / frame.dpr;
        frame.childY = foreground->parentY - foreground->y / frame.dpr;
      } else if (scrollExclusionChanged(backing) || (recordScroll && scroll->parent == backing)) {
        frame.forceFull = true;
      }
      if (!window && scroll && scroll->parent == backing) {
        if (!scrollExcludedSlots) {
          auto slots = std::make_shared<std::vector<int32_t>>(*excludedSlots);
          if (root == scrollRoot) {
            for (int child = core->table->integers(root)[peach_scene::kFirstChild]; child >= 0;
                 child = core->table->integers(child)[peach_scene::kNextSibling])
              slots->push_back(child);
          } else {
            slots->push_back(scrollRoot);
          }
          if (foreground) slots->push_back(foreground->slot);
          std::sort(slots->begin(), slots->end());
          scrollExcludedSlots = std::move(slots);
        }
        frame.excludedSlots = scrollExcludedSlots;
      } else {
        frame.excludedSlots = excludedSlots;
      }
    }
#endif
    const peach_paint::CssTransformQuery transforms{
      core,
      [](void* user, int slot) { return transformStyleHidesBackface(static_cast<peach_core*>(user), slot); },
      [](void* user, int slot) { return transformStylePreservesDepth(static_cast<peach_core*>(user), slot); },
      [](void* user, int slot, double* matrix) {
        return transformStyleDepthMatrix(static_cast<peach_core*>(user), slot, matrix);
      },
    };
    const peach_paint::CssTransformQueryScope queryScope(transforms);
    const auto rendered = renderWithInlineText(core, frame);
    if (rendered.painted && damage) peach_damage_end(damage);
    core->paintGen = clock[0];
    core->boundsGen = clock[1];
#if defined(PEACH_CORE_GPU)
    if (painter.gpu) peach_core_gpu::publish(*painter.gpu, backing, rendered.painted);
#endif
    return PEACH_OK;
  };
#if defined(PEACH_CORE_GPU)
  // the backing is a loop along the scroll: what comes into it is painted over what left it. px from the origin
  const auto updateScrollLoop = [&](bool record) {
    auto& scroll = *painter.scroll;
    const int slot = slotOf(core, scroll.node);
    const auto* d = core->table->doubles(slot);
    const double scale = core->active->device.scale;
    const double x = scroll.viewport.contentX + d[peach_scene::kScrollX] * scale;
    const double y = scroll.viewport.contentY + d[peach_scene::kScrollY] * scale;
    const bool vertical = scroll.height > std::ceil(scroll.viewport.height);
    double& origin = vertical ? scroll.y : scroll.x;
    const int length = vertical ? scroll.height : scroll.width, breadth = vertical ? scroll.width : scroll.height;
    const int room = length - int(std::ceil(vertical ? scroll.viewport.height : scroll.viewport.width));
    const double along = (vertical ? y : x) - origin, across = vertical ? x - scroll.x : y - scroll.y;
    const int at = int(std::lround(along));
    const int first = at >= scroll.first && at <= scroll.first + room ? scroll.first : at - room / 2;
    std::vector<std::array<double, 4>> areas;
    const bool kept = scroll.filled && std::abs(along - at) < 0.001 && std::abs(across) < 0.001 &&
        std::abs(first - scroll.first) < length &&
        (!record || (scroll.painted && !(peach_paint_node_flags(slot) & peach_paint::kNodeExternalPaint) &&
                     scroll.generation == core->painter->generation && scroll.dark == core->active->device.dark &&
                     peach_paint::paintedChanges(slot, *scroll.painted, areas)));
    bool painted = !kept;
    if (kept) {
      if (painter.scrollDamage < 0) painter.scrollDamage = peach_damage_create();
      const auto fill = [&](const SkIRect& area) {
        const int from = vertical ? area.top() : area.left(), to = vertical ? area.bottom() : area.right();
        for (int lap = int(std::floor(double(from) / length)) * length; lap < to; lap += length) {
          const double start = std::max(from, lap) - lap, end = std::min(to, lap + length) - lap;
          peach_damage_add(painter.scrollDamage, 0, (vertical ? area.left() : start) / scale,
              (vertical ? start : area.top()) / scale, (vertical ? area.right() : end) / scale,
              (vertical ? end : area.bottom()) / scale);
          origin += lap;
          const auto status = paint(peach_core_gpu::kScrollBacking, slot, false, painter.scrollDamage,
              scroll.width, scroll.height);
          origin -= lap;
          if (status != PEACH_OK) return status;
        }
        painted = true;
        return PEACH_OK;
      };
      const auto span = [&](int from, int to) {
        return vertical ? SkIRect::MakeLTRB(0, from, breadth, to) : SkIRect::MakeLTRB(from, 0, to, breadth);
      };
      // whole pixels with one to spare for antialiased edges, of what was painted and stays
      const auto stays = span(std::max(first, scroll.first), std::min(first, scroll.first) + length);
      std::vector<SkIRect> clips;
      if (first != scroll.first)
        clips.push_back(first > scroll.first ? span(scroll.first + length, first + length) : span(first, scroll.first));
      const size_t come = clips.size();
      for (const auto& [left, top, right, bottom] : areas) {
        auto clip = SkRect::MakeLTRB(left * scale - scroll.x, top * scale - scroll.y,
            right * scale - scroll.x, bottom * scale - scroll.y).roundOut().makeOutset(1, 1);
        if (!clip.intersect(stays)) continue;
        for (size_t other = come; other < clips.size();) {
          if (!SkIRect::Intersects(clips[other], clip.makeOutset(1, 1))) {
            ++other;
            continue;
          }
          clip.join(clips[other]);
          clips.erase(clips.begin() + other);
          other = come;
        }
        clips.push_back(clip);
      }
      for (const auto& clip : clips)
        if (const auto status = fill(clip); status != PEACH_OK) return status;
      scroll.first = first;
    } else {
      scroll.x = x;
      scroll.y = y;
      origin -= room / 2;
      scroll.first = 0;
      std::vector<std::array<double, 4>> all;
      scroll.painted.emplace();
      if (!peach_paint::paintedChanges(slot, *scroll.painted, all)) scroll.painted.reset();
      scroll.generation = core->painter->generation;
      scroll.dark = core->active->device.dark;
      const auto status = paint(peach_core_gpu::kScrollBacking, slot, false, 0, scroll.width, scroll.height);
      if (status != PEACH_OK) return status;
      scroll.filled = true;
    }
    const double tx = std::round(scroll.x - x) + (vertical ? 0 : scroll.first);
    const double ty = std::round(scroll.y - y) + (vertical ? scroll.first : 0);
    if (painted || tx != scroll.translatedX || ty != scroll.translatedY) {
      peach_core_gpu::placeScrollLoop(*painter.gpu, scroll.parent, vertical,
          (scroll.first % length + length) % length, tx, ty);
      scroll.translatedX = tx;
      scroll.translatedY = ty;
    }
    return PEACH_OK;
  };
  const auto updateScroll = [&](bool record) {
    if (loops) return updateScrollLoop(record);
    auto& scroll = *painter.scroll;
    const int slot = slotOf(core, scroll.node);
    const auto* d = core->table->doubles(slot);
    const double scale = core->active->device.scale;
    const double x = scroll.viewport.contentX + d[peach_scene::kScrollX] * scale;
    const double y = scroll.viewport.contentY + d[peach_scene::kScrollY] * scale;
    const bool followsHost = painter.forwardsLayers && painter.scrollSources.contains(scroll.node);
    const auto fits = [followsHost, compositedScroll](double offset, double viewport, int backing) {
      if (compositedScroll) return offset >= 1 && offset + viewport <= backing - 1;
      return offset >= -0.001 && offset + viewport <= backing + 0.001 &&
             (followsHost || std::abs(offset - std::round(offset)) < 0.001);
    };
    const bool repaint = record || !fits(x - scroll.x, scroll.viewport.width, scroll.width) ||
        !fits(y - scroll.y, scroll.viewport.height, scroll.height);
    if (repaint) {
      scroll.x = x - (scroll.width - scroll.viewport.width) / 2;
      scroll.y = y - (scroll.height - scroll.viewport.height) / 2;
      if (compositedScroll) {
        scroll.x = x - std::floor(x - scroll.x);
        scroll.y = y - std::floor(y - scroll.y);
      }
      const auto status = paint(peach_core_gpu::kScrollBacking, slot, false, 0, scroll.width, scroll.height);
      if (status != PEACH_OK) return status;
    }
    const double tx = compositedScroll ? scroll.x - x : std::round(scroll.x - x);
    const double ty = compositedScroll ? scroll.y - y : std::round(scroll.y - y);
    if (repaint || (!followsHost && (tx != scroll.translatedX || ty != scroll.translatedY))) {
      peach_core_gpu::moveScrollBacking(*painter.gpu, scroll.parent, tx, ty);
      scroll.translatedX = tx;
      scroll.translatedY = ty;
    }
    return PEACH_OK;
  };
  const auto moves = std::exchange(painter.scrollMoves, {});
  auto scrollMove = moves.node;
  // building both backings can miss the first motion frame's vblank.
  if (compositedScroll && std::exchange(painter.previousScrollMove, moves.node) != moves.node)
    scrollMove = 0;
  if (painter.scroll && !transition && !restoreDocument &&
      !rootsChanged &&
      moves.node == painter.scroll->node &&
      moves.covers(painter.frameRevision, painter.frameBounds, core->paintGen, core->boundsGen)) {
    const auto status = updateScroll(false);
    if (status != PEACH_OK) return status;
    painter.frameRevision = core->paintGen;
    painter.frameBounds = core->boundsGen;
    for (auto& [id, content] : painter.contents) {
      const auto* d = core->table->doubles(slotOf(core, content.node));
      content.revision = d[peach_scene::kSubGen];
      content.bounds = d[peach_scene::kBoundsGen];
    }
    if (!peach_core_gpu::submitFrame(*painter.gpu))
      return fail(core, PEACH_E_HOST, "graphite frame submission failed");
    writes.recording = observeWrites;
    writes.topology = core->topologyRevision;
    return PEACH_OK;
  }
#endif
  if (core->polylines)
    for (int slot = 0; slot < capacity(core); ++slot)
      if (surfaceOwns(core, slot) && live(core, slot) && core->table->slot(slot).kind == PEACH_NODE_BOX) preparePolyline(core, slot);
  for (int slot = 0; slot < capacity(core); ++slot) {
    if (!surfaceOwns(core, slot) || !live(core, slot) || core->table->slot(slot).kind != PEACH_NODE_VECTOR) continue;
    const auto& content = core->cold[slot];
    const auto* geometry = core->table->doubles(slot);
    auto& built = core->painter->vectors[slot];
    const double width = geometry[peach_scene::kWidth], height = geometry[peach_scene::kHeight];
    const bool viewportClip = core->table->integers(slot)[peach_scene::kOverflowClipAxis] == peach_scene::ClipBoth;
    const auto vecRev = content.vectorRevision();
    if (built.revision != vecRev || built.width != width || built.height != height ||
        built.viewportClip != viewportClip) {
      const auto& vec = content.vector();
      const auto picture = peachVectorPicture(vec.data(), vec.size(), width, height, viewportClip);
      peach_scene_set_picture_contents(slot, peach::pointerLane(picture.get()));
      built = {vecRev, width, height, viewportClip};
    }
    core->table->integers(slot)[peach_scene::kPaintKind] = peach_scene::kKindPicture;
  }
  const int frameRoot = slotOf(core, core->active->container);
  bool frameExclusionsChanged = false;
#if defined(PEACH_CORE_GPU)
  const auto retainedNode = painter.scroll ? painter.scroll->node : painter.lastHostedScroll;
  const bool repaintSettledScroll = compositedScroll && painter.scroll && !scrollMove;
  const auto scrollNode = scrollMove ? scrollMove : repaintSettledScroll ? 0 : retainedNode;
  const bool chooseHostedScroll = !moves.node && painter.forwardsLayers && !painter.scrollSources.empty() &&
      (!retainedNode || painter.scrollSourcesChanged);
  if (painter.gpu && (scrollNode || chooseHostedScroll || repaintSettledScroll)) {
    const bool stale = painter.frameRevision != core->paintGen || painter.frameBounds != core->boundsGen ||
        rootsChanged || transition || restoreDocument || repaintSettledScroll ||
        painter.scrollSourcesChanged;
    if (stale) {
      const auto scrollWindow = [&](peach_node node) -> std::optional<SurfacePaint::ScrollWindow> {
        const int slot = slotOf(core, node);
        if (slot < 0) return std::nullopt;
        const auto* css = painter.contentOnly ? cssScrollFor(core, slot) : nullptr;
        if (core->table->slot(slot).kind != PEACH_NODE_SCROLL && (!css || !css->userAxes))
          return std::nullopt;
        uint32_t parent = 1;
        peach_gpu_content_parent(core, node, &parent);
        if (const auto own = painter.contentOwners.find(node); own != painter.contentOwners.end())
          parent = own->second;
        else if (!parent)
          parent = 1;
        if (painter.contentOnly && parent == 1) return std::nullopt;
        const int root = parent == 1 ? slotOf(core, core->active->container)
                                    : slotOf(core, painter.contents.at(parent).node);
        if (root < 0) return std::nullopt;
        const auto* size = core->table->doubles(root);
        const double scale = core->active->device.scale;
        const int width = parent == 1 ? painter.target->width() : std::lround(size[peach_scene::kWidth] * scale);
        const int height = parent == 1 ? painter.target->height() : std::lround(size[peach_scene::kHeight] * scale);
        const bool followsHost = painter.forwardsLayers && painter.scrollSources.contains(node);
        peach_paint::ScrollViewport viewport;
        if (width > 0 && height > 0 &&
            peach_paint::retainedScrollViewport(root, slot, width, height, scale, parent != 1,
                                               followsHost, compositedScroll, *excludedSlots, viewport)) {
          if (const int margin = parent == 1 ? 0 : painter.contents.at(parent).margin) {
            const int pixels = std::lround(margin * scale);
            viewport.x += pixels;
            viewport.y += pixels;
            if (auto& front = viewport.foreground) {
              front->x += pixels;
              front->y += pixels;
              front->parentX += margin;
              front->parentY += margin;
            }
          }
          const bool vertical = css ? (css->userAxes & 2) != 0
              : (core->table->integers(slot)[peach_scene::kFlags] & peach_scene::kVerticalScroll) != 0;
          constexpr int maxSide = 8192, maxBytes = 32 * 1024 * 1024;
          const double foregroundBytes = viewport.foreground ?
              4.0 * viewport.foreground->width * viewport.foreground->height : 0;
          const int padding = compositedScroll ? 2 : 0;
          const double ahead = loops ? 1.25 : 2;
          const int windowWidth = static_cast<int>(std::ceil(viewport.width * (vertical ? 1 : ahead))) + padding;
          const int windowHeight = static_cast<int>(std::ceil(viewport.height * (vertical ? ahead : 1))) + padding;
          if (windowWidth <= maxSide && windowHeight <= maxSide &&
              4.0 * windowWidth * windowHeight + foregroundBytes <= maxBytes &&
              (!viewport.foreground || (viewport.foreground->width <= maxSide && viewport.foreground->height <= maxSide)))
            return SurfacePaint::ScrollWindow{node, parent, viewport, windowWidth, windowHeight};
        }
        return std::nullopt;
      };
      std::optional<SurfacePaint::ScrollWindow> next;
      if (!transition && !restoreDocument) {
        if (scrollNode) next = scrollWindow(scrollNode);
        if (chooseHostedScroll) {
          auto area = next ? next->viewport.width * next->viewport.height : 0;
          for (const auto& [node, tag] : painter.scrollSources) {
            if (node == scrollNode) continue;
            const auto candidate = scrollWindow(node);
            if (!candidate) continue;
            const auto pixels = candidate->viewport.width * candidate->viewport.height;
            if (pixels > area) {
              next = candidate;
              area = pixels;
            }
          }
        }
      }
      const bool sameLayer = painter.scroll && next && painter.scroll->parent == next->parent &&
          painter.scroll->node == next->node;
      if (painter.scroll && painter.scroll->viewport.foreground && (!next || !next->viewport.foreground || !sameLayer))
        peach_core_gpu::drop(*painter.gpu, kScrollForeground);
      if (!sameLayer) {
        if (painter.scroll) {
          previousScrollParent = painter.scroll->parent;
          peach_core_gpu::dropScrollBacking(*painter.gpu, previousScrollParent);
        }
        if (next) nextScrollParent = next->parent;
      }
      if (sameLayer && next->width == painter.scroll->width && next->height == painter.scroll->height &&
          next->viewport.clear == painter.scroll->viewport.clear && !rootsChanged && !transition && !restoreDocument) {
        next->x = painter.scroll->x;
        next->y = painter.scroll->y;
        next->filled = painter.scroll->filled;
        next->first = painter.scroll->first;
        next->painted = std::move(painter.scroll->painted);
        next->generation = painter.scroll->generation;
        next->dark = painter.scroll->dark;
      }
      createScrollViewport = next && !sameLayer;
      recordScroll = next.has_value();
      if (next && painter.forwardsLayers && painter.scrollSources.contains(next->node))
        painter.lastHostedScroll = next->node;
      painter.scroll = next;
    }
  }
  frameExclusionsChanged = painter.frameExclusionsChanged || readsExternalExclusions(frameRoot);
  const bool frameChanged = painter.frameRevision != core->paintGen || painter.frameBounds != core->boundsGen;
  if (!painter.contentOnly && (!painter.gpu || painter.contents.empty() || transition || restoreDocument ||
      frameExclusionsChanged || scrollExclusionChanged(1) || (frameChanged && !keepsBacking(1, frameRoot)))) {
#endif
    const auto status = paint(1, frameRoot, false, painter.damage,
        painter.target->width(), painter.target->height(), frameExclusionsChanged);
    if (status != PEACH_OK) return status;
#if defined(PEACH_CORE_GPU)
    painter.frameExclusionsChanged = false;
  }
  painter.frameRevision = core->paintGen;
  painter.frameBounds = core->boundsGen;
  for (auto& [id, content] : painter.contents) {
    const int slot = slotOf(core, content.node);
    const auto* d = core->table->doubles(slot);
    int width = std::lround(d[peach_scene::kWidth] * core->active->device.scale);
    int height = std::lround(d[peach_scene::kHeight] * core->active->device.scale);
    content.exclusionsChanged |= readsExternalExclusions(slot);
    if (width <= 0 || height <= 0) continue;
    const int room = 2 * std::lround(content.margin * core->active->device.scale);
    width += room;
    height += room;
    const bool sameTarget = !scrollExclusionChanged(id) && !content.exclusionsChanged &&
        content.width == width && content.height == height;
    const bool sameContents = content.revision == d[peach_scene::kSubGen] &&
        content.bounds == d[peach_scene::kBoundsGen];
    if (sameTarget && sameContents) continue;
    if (!sameTarget || content.revision < 0 || !keepsBacking(id, slot)) {
      if (content.damage < 0) content.damage = peach_damage_create();
      const auto status = paint(id, slot, true, content.damage, width, height, content.exclusionsChanged);
      if (status != PEACH_OK) return status;
    }
    content.revision = d[peach_scene::kSubGen];
    content.bounds = d[peach_scene::kBoundsGen];
    content.width = width;
    content.height = height;
    content.exclusionsChanged = false;
  }
  if (recordScroll) {
    const auto status = updateScroll(true);
    if (status != PEACH_OK) return status;
    const auto& scroll = *painter.scroll;
    const auto& view = scroll.viewport;
    peach_core_gpu::scrollViewport(*painter.gpu, scroll.parent, view.x, view.y, view.width, view.height,
                                   createScrollViewport);
    if (view.foreground) {
      const auto& front = *view.foreground;
      const auto status = paint(kScrollForeground, front.slot, true, 0, front.width, front.height);
      if (status != PEACH_OK) return status;
      const double ops[] = {
          peach_composite::kOpParent, double(kScrollForeground), double(scroll.parent), -1,
          peach_composite::kOpSetRange, double(kScrollForeground), peach_composite::kMatrix + 12,
          2, double(front.x), double(front.y),
      };
      if (!peach_core_gpu::commit(*painter.gpu, ops, std::size(ops)))
        return fail(core, PEACH_E_STATE, "invalid scroll foreground");
    }
  }
  painter.paintedContentsRevision = painter.contentsRevision;
  if (painter.gpu && !peach_core_gpu::submitFrame(*painter.gpu))
    return fail(core, PEACH_E_HOST, "graphite frame submission failed");
  writes.recording = observeWrites;
  writes.topology = core->topologyRevision;
#endif
  return PEACH_OK;
}
}  // namespace peach_core_impl

static sk_sp<SkSurface> cssPaintSurface(const SkIRect& pixels) {
  return SkSurfaces::Raster(SkImageInfo::Make(pixels.width(), pixels.height(),
      kRGBA_8888_SkColorType, kPremul_SkAlphaType, SkColorSpace::MakeSRGB()));
}

static void renderCssPaint(peach_core* core, SkSurface* target, peach_render::SurfaceRender frame) {
  peach_paint::ensurePaintCapacity(capacity(core));
  auto* clock = peach_scene_bookkeeping_clock();
  clock[0] = core->paintGen;
  clock[1] = core->boundsGen;
  if (target) frame.canvas = target->getCanvas();
  frame.surface = target;
  frame.dpr = core->active->device.scale;
  frame.frameMs = core->active->time;
  renderWithInlineText(core, frame);
  core->paintGen = clock[0];
  core->boundsGen = clock[1];
}

static std::optional<peach_paint::ViewTransitionCapture> captureViewTransition(peach_core* core) {
  using namespace peach_scene;
  using namespace peach_core_impl;
  const int root = slotOf(core, core->active->container);
  const double scale = core->active->device.scale;
  const auto viewport = SkIRect::MakeWH(std::lround(core->active->device.width * scale),
      std::lround(core->active->device.height * scale));
  if (root < 0 || viewport.isEmpty() || !painterReady(core)) return {};
#if defined(PEACH_CORE_GPU)
  if (!surfacePaint(core).contents.empty()) return {};
#endif
  struct NamedBox { int slot; std::string_view name; SkIRect pixels; };
  std::vector<NamedBox> boxes{{root, "root", viewport}};
  std::vector<int32_t> named;
  for (const auto& [slot, name] : cssStyleViewTransitionNames(core)) {
    int ancestor = slot;
    while (ancestor >= 0 && ancestor != root)
      ancestor = core->table->integers(ancestor)[kParent];
    if (ancestor != root || slot == root) continue;
    const auto* geometry = core->table->doubles(slot);
    if (!(geometry[kWidth] > 0 && geometry[kHeight] > 0)) continue;
    const auto* location = peach_scene_absolute_position(slot, 1, 0);
    const auto bounds = SkRect::MakeXYWH(location[0] * scale, location[1] * scale,
        geometry[kWidth] * scale, geometry[kHeight] * scale);
    if (!SkRect::Intersects(bounds, SkRect::Make(viewport))) continue;
    boxes.push_back({slot, name, bounds.roundOut()});
    named.push_back(slot);
  }
  std::sort(named.begin(), named.end());
  const auto excludedSlots = std::make_shared<const std::vector<int32_t>>(std::move(named));
  peach_paint::ViewTransitionCapture result;
  for (const auto& box : boxes) {
    if (result.images.contains(box.name)) return {};
    auto target = cssPaintSurface(box.pixels);
    if (!target) return {};
    peach_render::SurfaceRender frame;
    frame.root = box.slot;
    frame.physicalWidth = target->width();
    frame.physicalHeight = target->height();
    if (box.slot != root) {
      frame.paintSelf = true;
      const auto* geometry = core->table->doubles(box.slot);
      frame.childX = -geometry[kX];
      frame.childY = -geometry[kY];
    } else std::fill(std::begin(frame.clear), std::end(frame.clear), 1.0f);
    frame.excludedSlots = excludedSlots;
    renderCssPaint(core, target.get(), frame);
    auto image = target->makeImageSnapshot();
    if (!image) return {};
    result.order.emplace_back(box.name);
    result.images.emplace(box.name, peach_paint::ViewTransitionImage{SkRect::Make(box.pixels), std::move(image)});
  }
  return result;
}

extern "C" double peach_css_view_transition(peach_core* core, peach_surface surface,
    peach_css_view_transition_stage stage) {
  using namespace peach_core_impl;
  const SurfaceScope scope(core, surface);
  if (!scope || core->active->transaction) return 0;
  auto& transition = surfacePaint(core).viewTransition;
  const auto requestFrame = [core] {
    if (core->services.request_frame) core->services.request_frame(core->services.user, core->active->surface);
  };
  if (stage == PEACH_CSS_TRANSITION_SKIP) {
    if (transition) {
      transition.reset();
      requestFrame();
    }
    return 0;
  }
  if (stage == PEACH_CSS_TRANSITION_CAPTURE_OLD) {
    transition.reset();
    auto old = captureViewTransition(core);
    if (!old) return 0;
    transition = std::make_unique<peach_paint::CssViewTransition>();
    transition->order = old->order;
    transition->oldFrame = std::move(*old);
    requestFrame();
    return 1;
  }
  if (stage != PEACH_CSS_TRANSITION_CAPTURE_NEW || !transition || std::isfinite(transition->startTime)) return 0;
  auto next = captureViewTransition(core);
  if (!next) {
    transition.reset();
    requestFrame();
    return 0;
  }
  transition->start(std::move(*next), core->active->time);
  requestFrame();
  return peach_paint::CssViewTransition::duration;
}

#if defined(__APPLE__)
sk_sp<SkImage> peach_paint::renderCssBackdrop(peach_core* core, int slot, const SkIRect& screenPixels,
                                             CssBackdropCache& cache) {
  using namespace peach_scene;
  const auto& device = core->active->device;
  const int width = std::lround(device.width * device.scale);
  const int height = std::lround(device.height * device.scale);
  if (screenPixels.isEmpty() || !SkIRect::MakeWH(width, height).contains(screenPixels) ||
      !live(core, slot) || cssBackdropCapture) return {};
  for (int at = slot; at >= 0; at = core->table->integers(at)[kParent]) {
    const auto* i = core->table->integers(at);
    const auto* d = core->table->doubles(at);
    const auto& facts = nodeFacts(at);
    if ((at != slot && (d[kOpacity] != 1 || facts.cssClip || facts.gradientMask)) ||
        (i[kPaintBits] & kPaintMixBlend) || cssHasForegroundFilter(at) ||
        (at != slot && cssHasBackdropFilter(at)) ||
        (at != slot && (i[kPaintBits] & kPaintClip) &&
         std::any_of(d + kRadii, d + kRadii + 4, [](double radius) { return radius != 0; })))
      return {};
  }
  // a picture drawn at half its size still gives each pixel the mean of its four, where any smaller one would skip
  // some. the filter halves the page as drawn as far as the blur allows
  const int reduction = cssBackdropHalves(cssBackdropBlur(slot) * device.scale) ? 2 : 1;
  const auto target = cssPaintSurface(SkIRect::MakeWH((screenPixels.width() + reduction - 1) / reduction,
      (screenPixels.height() + reduction - 1) / reduction));
  if (!target) return {};
  target->getCanvas()->scale(1.f / reduction, 1.f / reduction);
  target->getCanvas()->translate(-screenPixels.left(), -screenPixels.top());
  peach_render::SurfaceRender frame;
  frame.root = slotOf(core, core->active->container);
  frame.physicalWidth = width;
  frame.physicalHeight = height;
  CssBackdropCapture capture{slot, target.get(), screenPixels, cache, reduction};
  cssBackdropCapture = &capture;
  renderCssPaint(core, target.get(), frame);
  cssBackdropCapture = nullptr;
  return std::move(capture.image);
}

#if defined(SK_BUILD_FOR_IOS)
peach_paint::CssEffectsViewport peach_paint::cssEffectsViewport(peach_core* core) {
  for (const int slot : core->painter->cssBlendSlots) {
    if (!peach_layout::usesCssLayout(slot)) continue;
    const auto* node = core->table->integers(slot);
    if (node[peach_scene::kPaintKind] != peach_scene::kKindSkip &&
        !(node[peach_scene::kFlags] & peach_scene::kDisplayContents))
      return {slotOf(core, core->active->container), true};
  }
  if (core->painter->cssFilterSlots.size() >= 2) return {slotOf(core, core->active->container), false};
  return {};
}
#endif

std::array<double, 2> peach_paint::cssForegroundRevision(peach_core* core, int slot) {
  const auto* node = core->table->integers(slot);
  const auto& facts = nodeFacts(slot);
  if (core->table->slot(slot).kind == PEACH_NODE_IMAGE && node[peach_scene::kFirstChild] < 0 &&
      !facts.cssClip && !facts.gradientMask && !cssHasBackdropFilter(slot) &&
      !(facts.flags & kNodeSingularTransform) && !peach_style_store::gradientLayerCount(slot))
    return {core->cold[slot].localPaintRevision, -1};
  return {core->table->doubles(slot)[peach_scene::kSubGen], core->boundsGen};
}

bool peach_paint::cssForegroundSource(peach_core* core, int slot, CssForegroundSource& source) {
  SkIRect pixels;
  if (!live(core, slot) || cssForegroundCapture >= 0) return false;
  if (slot == slotOf(core, core->active->container)) {
    const auto& device = core->active->device;
    pixels = SkIRect::MakeWH(std::lround(device.width * device.scale),
                            std::lround(device.height * device.scale));
    if (pixels.isEmpty()) return false;
  } else if (!cssHasForegroundFilter(slot) || !cssForegroundExtent(slot, core->active->device.scale, pixels)) {
    return false;
  }
  source = {core, slot, pixels};
  return true;
}

SkImageInfo peach_paint::CssForegroundSource::info() const {
  return SkImageInfo::Make(pixels.width(), pixels.height(),
      kRGBA_8888_SkColorType, kPremul_SkAlphaType, SkColorSpace::MakeSRGB());
}

static void drawCssForeground(const peach_paint::CssForegroundSource& source, SkCanvas* canvas,
                              SkSurface* surface) {
  using namespace peach_scene;
  const auto* geometry = source.core->table->doubles(source.slot);
  const double scale = source.core->active->device.scale;
  peach_render::SurfaceRender frame;
  frame.canvas = canvas;
  frame.root = source.slot;
  frame.paintSelf = true;
  frame.physicalWidth = source.pixels.width();
  frame.physicalHeight = source.pixels.height();
  frame.childX = -geometry[kX] - source.pixels.left() / scale;
  frame.childY = -geometry[kY] - source.pixels.top() / scale;
  peach_paint::cssForegroundCapture = source.slot;
  renderCssPaint(source.core, surface, frame);
  peach_paint::cssForegroundCapture = -1;
}

void peach_paint::CssForegroundSource::draw(void* user, SkSurface* target) {
  drawCssForeground(*static_cast<CssForegroundSource*>(user), target->getCanvas(), target);
}

sk_sp<SkPicture> peach_paint::CssForegroundSource::recordBox() const {
  using namespace peach_scene;
  const auto* node = core->table->integers(slot);
  const auto& facts = nodeFacts(slot);
  constexpr int solidBox = kPaintFill | kPaintAntialias | kPaintFold | kPaintLayer |
      kPaintCaRounded | kPaintSizeFree;
  if (core->table->slot(slot).kind != PEACH_NODE_BOX || node[kFirstChild] >= 0 ||
      !(node[kPaintBits] & kPaintFill) || (node[kPaintBits] & ~solidBox) || facts.cssClip ||
      facts.gradientMask || cssHasBackdropFilter(slot)) return {};
  SkPictureRecorder recorder;
  drawCssForeground(*this, recorder.beginRecording(pixels.width(), pixels.height()), nullptr);
  return recorder.finishRecordingAsPicture();
}

sk_sp<SkImage> peach_paint::CssForegroundSource::raster() {
  const auto target = SkSurfaces::Raster(info());
  if (!target) return {};
  draw(this, target.get());
  return target->makeImageSnapshot();
}
#endif

std::optional<double> peach_core_impl::painterCssFontMetric(peach_core* core, std::string_view family,
    double size, int weight, bool italic, CssFontMetric metric) {
  auto& source = core->painter->source;
  if (auto* fonts = source.fonts()) {
    const SkFontStyle style(weight, SkFontStyle::kNormal_Width,
        italic ? SkFontStyle::kItalic_Slant : SkFontStyle::kUpright_Slant);
    for (auto& typeface : fonts->findTypefaces(source.resolveFamilies(family), style)) {
      // blink's font cache uses hundredths of a point for these metrics.
      SkFont font(typeface, std::floor(static_cast<float>(size) * 100) / 100);
      font.setHinting(SkFontHinting::kNone);
      font.setSubpixel(true);
      font.setLinearMetrics(true);
      if (metric != CssFontMetric::ZeroAdvance) {
        SkFontMetrics metrics;
        font.getMetrics(&metrics);
        // a line of text rounds each part of its height
        const double value = metric == CssFontMetric::XHeight ? metrics.fXHeight
            : std::round(-metrics.fAscent) + std::round(metrics.fDescent) + std::round(metrics.fLeading);
        return value > 0 ? std::optional(value) : std::nullopt;
      }
      if (const auto glyph = font.unicharToGlyph('0')) {
        return font.getWidth(glyph);
      }
    }
  }
  return {};
}

extern "C" double peach_closure_zero_advance(peach_core* core, const char* family, size_t length,
    double size, int weight, int italic) {
  return painterCssFontMetric(core, {family, length}, size, weight, italic,
      CssFontMetric::ZeroAdvance).value_or(size * 0.5);
}

extern "C" peach_status peach_closure_font(peach_core* core, peach_atom family, const uint8_t* bytes,
    size_t len) {
  if (!core || !bytes || !len || core->active->transaction) return PEACH_E_INVALID;
  const char* name;
  size_t length;
  if (peach_core_atom_string(core, family, &name, &length) != PEACH_OK) return PEACH_E_INVALID;
  auto& painter = *core->painter;
  const auto manager = fontDecoder(painter);
  if (!painter.catalog) painter.catalog = std::make_unique<peach_text::FontCatalog>();
  if (painter.catalog->add(manager->makeFromData(SkData::MakeWithCopy(bytes, len)), std::string_view(name, length)).empty())
    return PEACH_E_INVALID;
  updateFonts(core);
  relayoutAfterFontChange(core);
  return PEACH_OK;
}
#if defined(PEACH_CORE_GPU)
peach_status peach_core_gpu::attach(peach_core* core, peach_surface surface, WGPUDevice device,
    WGPUTextureFormat format, PipelineKeyCache* pipelineKeys, bool contentOnly,
    bool compositedHostScroll, FrameThread* thread) {
  const SurfaceScope scope(core, surface);
  if (!scope || !device) return PEACH_E_INVALID;
  auto gpu = make(device, format, pipelineKeys, thread);
  if (!gpu) return fail(core, PEACH_E_HOST, "graphite cannot run on the device");
  auto& layers = surfacePaint(core).layers;
  std::vector<int> shown;
  for (size_t slot = 0; slot < layers.size(); ++slot)
    if (layers[slot]) shown.push_back(static_cast<int>(slot));
  layers.clear();
  for (const int slot : shown) painterImage(core, slot);
  surfacePaint(core).gpu = std::move(gpu);
  surfacePaint(core).contentOnly = contentOnly;
  surfacePaint(core).scroll.reset();
  surfacePaint(core).previousScrollMove = 0;
  surfacePaint(core).lastHostedScroll = 0;
  surfacePaint(core).forwardsLayers = false;
  // a composited scroll hosts its positioned descendants so they move with its layer
  if (std::exchange(surfacePaint(core).compositedHostScroll, compositedHostScroll) != compositedHostScroll)
    core->active->cssPositionProjectionDirty = true;
  surfacePaint(core).publishedScrollSource = {};
  for (auto& [id, content] : surfacePaint(core).contents) {
    peach_core_gpu::retain(*surfacePaint(core).gpu, id);
    content.revision = -1;
  }
  surfacePaint(core).frameRevision = -1;
  return PEACH_OK;
}
void peach_core_gpu::trim(peach_core* core, peach_surface surface, bool full) {
  const SurfaceScope scope(core, surface);
  if (!scope) return;
  if (auto& gpu = surfacePaint(core).gpu) peach_core_gpu::trim(*gpu, full);
}
int peach_core_gpu::fitContentShadow(peach_core* core, peach_surface surface, uint32_t id) {
  const SurfaceScope scope(core, surface);
  if (!scope) return 0;
  auto& contents = surfacePaint(core).contents;
  const auto content = contents.find(id);
  if (content == contents.end()) return 0;
  double reach = 0;
  for (const auto& shadow : shadowStyleBoxes(core->shadowStyles, core, slotOf(core, content->second.node)))
    if (!shadow.inset)
      reach = std::max(reach, std::max(std::abs(shadow.offsetX), std::abs(shadow.offsetY)) + shadow.blur + shadow.spread);
  // a multiple of four stays on whole pixels at every quarter scale
  return content->second.margin = int(std::ceil(reach / 4)) * 4;
}
#if !defined(__EMSCRIPTEN__)
bool peach_core_gpu::presentContent(peach_core* core, peach_surface surface, uint32_t id,
    std::function<WGPUTexture()> target, std::function<void()> presented) {
  const SurfaceScope scope(core, surface);
  return scope && surfacePaint(core).gpu && presentContent(*surfacePaint(core).gpu, id,
      core->active->time, std::move(target), std::move(presented));
}
#endif
extern "C" peach_status peach_gpu_attach(peach_core* core, peach_surface surface, WGPUDevice device,
    WGPUTextureFormat format) {
  return peach_core_gpu::attach(core, surface, device, format, nullptr, false, false);
}
extern "C" peach_status peach_gpu_content(peach_core* core, peach_surface surface, uint32_t id,
    peach_node node, int inlineOnly) {
  const SurfaceScope scope(core, surface);
  if (!scope || id < 2 || id >= peach_core_gpu::kScrollWrap || core->active->transaction) return PEACH_E_INVALID;
  auto& painter = surfacePaint(core);
  if (!painter.gpu) return PEACH_E_STATE;
  const int slot = node ? surfaceSlot(core, node) : -1;
  if (node && slot < 0) return PEACH_E_STALE_HANDLE;
  if (node) {
    if (node == core->active->container) return PEACH_E_INVALID;
    const auto owner = painter.contentOwners.find(node);
    const auto inlineOwner = painter.inlineOwners.find(node);
    if ((owner != painter.contentOwners.end() && owner->second != id) ||
        (inlineOwner != painter.inlineOwners.end() && inlineOwner->second != id))
      return PEACH_E_INVALID;
  }
  if (const auto found = painter.inlineContents.find(id); found != painter.inlineContents.end()) {
    if (inlineOnly && node == found->second) return PEACH_OK;
    painter.inlineOwners.erase(found->second);
    painter.inlineContents.erase(found);
    ++painter.inlineContentsRevision;
  }
  if (const auto found = painter.contents.find(id); found != painter.contents.end()) {
    if (!inlineOnly && node == found->second.node) return PEACH_OK;
    contentExclusionChanged(core, painter, slotOf(core, found->second.node));
    painter.contentOwners.erase(found->second.node);
    if (node && !inlineOnly) {
      found->second.node = node;
      found->second.exclusionsChanged = true;
      painter.contentOwners.emplace(node, id);
      contentExclusionChanged(core, painter, slot);
      ++painter.contentsRevision;
      painter.frameRevision = -1;
      return PEACH_OK;
    }
    if (found->second.damage >= 0) peach_damage_dispose(found->second.damage);
    painter.contents.erase(found);
    ++painter.contentsRevision;
    peach_core_gpu::drop(*painter.gpu, id);
    painter.frameRevision = -1;
  }
  if (node && inlineOnly) {
    painter.inlineContents.emplace(id, node);
    painter.inlineOwners.emplace(node, id);
    ++painter.inlineContentsRevision;
  } else if (node) {
    painter.contents.emplace(id, SurfacePaint::Content{node});
    painter.contentOwners.emplace(node, id);
    contentExclusionChanged(core, painter, slot);
    ++painter.contentsRevision;
    peach_core_gpu::retain(*painter.gpu, id);
    painter.frameRevision = -1;
  }
  return PEACH_OK;
}
extern "C" peach_status peach_gpu_content_commit(peach_core* core, peach_surface surface, const double* ops, size_t count) {
  const SurfaceScope scope(core, surface);
  if (!scope || !ops || count > 65536 || core->active->transaction ||
      !peach_composite::LayerTree::wellFormed(ops, count, peach_core_gpu::kScrollWrap)) return PEACH_E_INVALID;
  if (!surfacePaint(core).gpu) return PEACH_E_STATE;
  return peach_core_gpu::commit(*surfacePaint(core).gpu, ops, count) ? PEACH_OK : PEACH_E_INVALID;
}
extern "C" peach_status peach_gpu_content_compose(peach_core* core, peach_surface surface, uint32_t id, WGPUTexture target) {
  const SurfaceScope scope(core, surface);
  if (!scope || !target || id < 2) return PEACH_E_INVALID;
  if (!surfacePaint(core).gpu) return PEACH_E_STATE;
  return peach_core_gpu::composeContent(*surfacePaint(core).gpu, id, target, core->active->time)
      ? PEACH_OK : PEACH_E_STATE;
}
extern "C" peach_status peach_gpu_content_generation(peach_core* core, peach_surface surface, uint32_t id, uint64_t* out) {
  const SurfaceScope scope(core, surface);
  if (!scope || !out || id < 2) return PEACH_E_INVALID;
  if (!surfacePaint(core).gpu) return PEACH_E_STATE;
  *out = peach_core_gpu::contentGeneration(*surfacePaint(core).gpu, id);
  return PEACH_OK;
}
extern "C" peach_status peach_gpu_content_parent(peach_core* core, peach_node node, uint32_t* out) {
  if (!core || !out) return PEACH_E_INVALID;
  const SurfaceScope scope(core, node);
  if (!scope) return PEACH_E_STALE_HANDLE;
  const int slot = slotOf(core, node);
  if (slot < 0) return PEACH_E_STALE_HANDLE;
  *out = 0;
  auto& painter = surfacePaint(core);
  if (painter.contentOwners.empty() && painter.inlineOwners.empty()) return PEACH_OK;
  for (int at = core->table->integers(slot)[peach_scene::kParent]; at >= 0;
      at = core->table->integers(at)[peach_scene::kParent]) {
    const auto parent = core->table->handle(at);
    if (const auto owner = painter.inlineOwners.find(parent); owner != painter.inlineOwners.end()) {
      *out = owner->second;
      return PEACH_OK;
    }
    if (const auto owner = painter.contentOwners.find(parent);
        owner != painter.contentOwners.end()) {
      *out = owner->second;
      return PEACH_OK;
    }
  }
  return PEACH_OK;
}
extern "C" peach_status peach_gpu_mount_path(peach_core* core, peach_node node, uint32_t content,
    const double** out, size_t* count) {
  if (!core || !out || !count) return PEACH_E_INVALID;
  const SurfaceScope scope(core, node);
  if (!scope) return PEACH_E_STALE_HANDLE;
  if (core->active->transaction) return PEACH_E_INVALID;
  const int slot = slotOf(core, node);
  if (slot < 0) return PEACH_E_STALE_HANDLE;
  auto& painter = surfacePaint(core);
  int root = -1;
  if (content) {
    const auto node = painter.contentRoot(content);
    if (!node) return PEACH_E_INVALID;
    root = slotOf(core, node);
    if (root < 0) return PEACH_E_STALE_HANDLE;
  }
  auto& values = painter.mountPath;
  values.clear();
  int at = slot;
  for (; at >= 0 && at != root; at = core->table->integers(at)[peach_scene::kParent]) {
    const auto* i = core->table->integers(at);
    if (at != slot && (i[peach_scene::kFlags] & peach_scene::kDisplayContents)) continue;
    const auto* d = core->table->doubles(at);
    const bool posed = i[peach_scene::kFlags] & peach_scene::kPresentedBox;
    values.insert(values.end(), {d[posed ? peach_scene::kPresentedX : peach_scene::kX],
      d[posed ? peach_scene::kPresentedY : peach_scene::kY],
      d[posed ? peach_scene::kPresentedWidth : peach_scene::kWidth],
      d[posed ? peach_scene::kPresentedHeight : peach_scene::kHeight],
      i[peach_scene::kPaintKind] == peach_scene::kKindSkip ? 0 : d[peach_scene::kOpacity],
      double(bool(i[peach_scene::kPaintBits] & peach_scene::kPaintClip)),
      d[peach_scene::kRadii], d[peach_scene::kRadii + 1], d[peach_scene::kRadii + 2], d[peach_scene::kRadii + 3],
      d[peach_scene::kShape], d[peach_scene::kScrollX], d[peach_scene::kScrollY],
      d[peach_scene::kZoomScale] > 0 ? d[peach_scene::kZoomScale] : 1, double(hitStyle(core, at).mount)});
    for (int field = 0; field < 9; ++field)
      values.push_back(i[peach_scene::kFlags] & peach_scene::kTransform ? d[peach_scene::kMatrix + field] : double(field % 4 == 0));
  }
  if (root >= 0 && at != root) return PEACH_E_INVALID;
  *out = values.data(); *count = values.size();
  return PEACH_OK;
}
namespace {
int mountPaintParent(peach_core* core, int slot) {
  const auto* i = core->table->integers(slot);
  if (!(i[peach_scene::kFlags] & peach_scene::kHoisted)) return i[peach_scene::kParent];
  const int parent = peach_paint::cssPaintParent(slot);
  return parent < 0 ? -2 : parent;
}
// a box that paints and clips nothing should not snap a foreground canvas
// across a transform, which clips translated descendants to the untransformed
// wrapper box or applies the transform both in the canvas and on its mount path.
bool transparentMountWrapper(peach_core* core, int slot) {
  using namespace peach_scene;
  if (core->table->slot(slot).kind != PEACH_NODE_BOX) return false;
  const auto* i = core->table->integers(slot);
  const auto* d = core->table->doubles(slot);
  if (i[kPaintKind] != kKindBox) return false;
  constexpr int ownPaint = kPaintFill | kPaintBorder | kPaintClip | kPaintShadow |
      kPaintBlendLayer | kPaintFillBlend | kPaintGradient | kPaintGlass | kPaintOutline |
      kPaintBorderImage | kPaintBorderClipsContent | kPaintMixBlend;
  if ((i[kPaintBits] & ownPaint) ||
      (i[kFlags] & (kOverflowClip | kPortalView | kSourceLayerProjection | kMaskSlot)))
    return false;
  if (d[kOpacity] < 1 || d[kScrollX] != 0 || d[kScrollY] != 0) return false;
  const auto& facts = peach_paint::nodeFacts(slot);
  return !facts.cssClip && !facts.gradientMask && !facts.cssBlendIsolation &&
      !facts.uikitScroll && !peach_paint::cssHasForegroundFilter(slot) &&
      !peach_paint::cssHasBackdropFilter(slot);
}
bool mountHasTransform(peach_core* core, int slot) {
  if (core->table->integers(slot)[peach_scene::kFlags] & peach_scene::kTransform) return true;
  for (const auto& motion : core->cold[slot].motions())
    if (motion.property <= PEACH_MOTION_ROTATE_Z) return true;
  return false;
}
bool emptyMountBranch(peach_core* core, int slot, int& remaining,
                      const SurfacePaint* painter = nullptr) {
  using namespace peach_scene;
  constexpr int noInk = kPaintAntialias | kPaintSizeFree | kPaintFold | kPaintLayer |
      kPaintClip | kPaintClipBorderBox;
  const auto* i = core->table->integers(slot);
  if (--remaining < 0 || core->table->slot(slot).kind != PEACH_NODE_BOX ||
      i[kPaintKind] != kKindBox || (i[kPaintBits] & ~noInk) ||
      (i[kFlags] & ~(kOverflowClip | kExtentClip)) || peach_paint::surfaceFrameDraws(slot) ||
      peach_paint::hostedPortalViews(slot) || peach_layout::inlineBoxPainted(slot))
    return false;
  const auto& facts = peach_paint::nodeFacts(slot);
  if (facts.cssClip || facts.gradientMask || facts.cssBlendIsolation || facts.uikitScroll ||
      (facts.flags & (peach_paint::kNodeExternalPaint | peach_paint::kNodeLiveCapture)) ||
      peach_paint::cssHasForegroundFilter(slot) || peach_paint::cssHasBackdropFilter(slot))
    return false;
  for (const int child : peach_paint::paintOrder(slot)) {
    if (!live(core, child)) continue;
    if (painter && painter->contentOwners.contains(core->table->handle(child))) continue;
    if (!emptyMountBranch(core, child, remaining, painter)) return false;
  }
  return true;
}
bool contentNeedsBacking(peach_core* core, int root, const SurfacePaint& painter) {
  int remaining = 16;
  return !emptyMountBranch(core, root, remaining, &painter);
}
bool unwrapMountForeground(peach_core* core, int slot) {
  using namespace peach_scene;
  if (!transparentMountWrapper(core, slot)) return false;
  const auto& children = peach_paint::paintOrder(slot);
  if (children.empty()) return false;
  // a scroll node cannot root a foreground canvas because mount paths stop at
  // the content root and would drop the scroll offset from mounted children.
  for (int child : children)
    if (live(core, child) && (core->table->slot(child).kind == PEACH_NODE_SCROLL ||
        peach_paint::nodeFacts(child).uikitScroll))
      return false;
  if (mountHasTransform(core, slot)) return true;
  // only unwrap an untransformed wrapper when it holds a single transformed
  // transparent wrapper, so mounting a transformed sibling inside a multi-child
  // foreground root never tears down sibling native controls such as inputs.
  return children.size() == 1 && live(core, children[0]) &&
      mountHasTransform(core, children[0]) && transparentMountWrapper(core, children[0]);
}
// a display none subtree paints nothing and, as in fabric, mounts no views
bool mountHidden(peach_core* core, int slot) {
  const auto& cold = core->cold[slot];
  const auto& layout = cold.layout();
  return cold.hiddenByParent || (layout.unit[peach_core_style::k_display] &&
      layout.value[peach_core_style::k_display] == PEACH_ENUM_display_none);
}
}  // namespace

extern "C" peach_status peach_gpu_mount_revision(peach_core* core, peach_surface surface, uint32_t* out) {
  const SurfaceScope scope(core, surface);
  if (!scope || !out || core->active->transaction) return PEACH_E_INVALID;
  auto& painter = surfacePaint(core);
  auto& mounts = painter.mounts;
  bool orderChanged = mounts.contents != painter.contentsRevision ||
      mounts.inlineContents != painter.inlineContentsRevision ||
      mounts.topology != core->topologyRevision || mounts.liveness != livenessRevision(core);
  const bool transaction = mounts.transaction != core->active->transactionGeneration;
  const bool geometry = mounts.paint != core->paintGen || mounts.bounds != core->boundsGen;
  const auto moves = std::exchange(painter.mountScrollMoves, {});
  const bool scrollOnly = geometry &&
      moves.covers(mounts.paint, mounts.bounds, core->paintGen, core->boundsGen);
  const bool hostedScrollOnly = scrollOnly && !moves.node;
  if (!orderChanged && (transaction || (geometry && !hostedScrollOnly))) {
    for (const auto& [slot, parent] : mounts.paintParents)
      if (mountPaintParent(core, slot) != parent) {
        orderChanged = true;
        break;
      }
    if (!orderChanged)
      for (const auto& [slot, children] : mounts.children)
        if (peach_paint::paintOrder(slot) != children) {
          orderChanged = true;
          break;
        }
    if (!orderChanged)
      for (const auto& [slot, unwrap] : mounts.unwrapped)
        if (unwrapMountForeground(core, slot) != unwrap) {
          orderChanged = true;
          break;
        }
    if (!orderChanged)
      for (const auto& [slot, empty] : mounts.empty) {
        int remaining = 16;
        if (emptyMountBranch(core, slot, remaining) != empty) {
          orderChanged = true;
          break;
        }
      }
    if (!orderChanged)
      for (const auto& [slot, hidden] : mounts.hidden)
        if (mountHidden(core, slot) != hidden) {
          orderChanged = true;
          break;
        }
    if (!orderChanged)
      for (const auto& [slot, needsBacking] : mounts.needsBacking)
        if (contentNeedsBacking(core, slot, painter) != needsBacking) {
          orderChanged = true;
          break;
        }
  }
  const bool pathsChanged = transaction ||
      (geometry && (!scrollOnly || mounts.scrollAncestors.contains(moves.node)));
  // the low bit tells the host whether the new revision also changes order.
  if (orderChanged || pathsChanged)
    mounts.revision = ((mounts.revision & ~1u) + 2u) | uint32_t(orderChanged);
  mounts.paint = core->paintGen;
  mounts.bounds = core->boundsGen;
  mounts.contents = painter.contentsRevision;
  mounts.inlineContents = painter.inlineContentsRevision;
  mounts.topology = core->topologyRevision;
  mounts.liveness = livenessRevision(core);
  mounts.transaction = core->active->transactionGeneration;
  mounts.beginOrder = true;
  *out = mounts.revision;
  return PEACH_OK;
}
extern "C" peach_status peach_gpu_mount_order(peach_core* core, peach_surface surface, uint32_t content,
    const peach_node* nativeNodes, size_t nativeCount, size_t visualCount, const uint64_t** out,
    size_t* count, uint32_t* needs_backing) {
  const SurfaceScope scope(core, surface);
  if (!scope || !out || !count || !needs_backing || visualCount > nativeCount || (nativeCount && !nativeNodes) ||
      core->active->transaction) return PEACH_E_INVALID;
  auto& painter = surfacePaint(core);
  auto& mounts = painter.mounts;
  if (std::exchange(mounts.beginOrder, false)) {
    mounts.children.clear();
    mounts.paintParents.clear();
    mounts.unwrapped.clear();
    mounts.empty.clear();
    mounts.hidden.clear();
    mounts.needsBacking.clear();
  }
  const auto paintOrder = [&](int slot) -> const std::vector<int32_t>& {
    const auto& children = peach_paint::paintOrder(slot);
    mounts.children.try_emplace(slot, children);
    return children;
  };
  auto& order = painter.mountOrder;
  order.clear();
  int root = slotOf(core, core->active->container);
  if (content) root = slotOf(core, painter.contentRoot(content));
  *needs_backing = 1;
  if (content && root >= 0) {
    const bool needed = contentNeedsBacking(core, root, painter);
    mounts.needsBacking.try_emplace(root, needed);
    *needs_backing = needed;
  }
  auto& scrolls = mounts.scrollAncestors;
  if (!content) scrolls.clear();
  if (!nativeCount) {
    *out = nullptr;
    *count = 0;
    return PEACH_OK;
  }
  constexpr uint32_t visual = 1;
  constexpr uint32_t interaction = 2;
  constexpr uint32_t attachment = visual | interaction;
  auto& branches = painter.mountBranches;
  branches.resize(capacity(core));
  painter.mountEpoch += attachment + 1;
  if (!painter.mountEpoch) {
    std::fill(branches.begin(), branches.end(), 0);
    painter.mountEpoch = attachment + 1;
  }
  const auto epoch = painter.mountEpoch;
  bool knownBranches = true;
  for (size_t index = 0; index < nativeCount; ++index) {
    const int slot = surfaceSlot(core, nativeNodes[index]);
    if (slot < 0) continue;
    if (!content)
      for (int at = core->table->integers(slot)[peach_scene::kParent]; at >= 0;
           at = core->table->integers(at)[peach_scene::kParent])
        if (isScrollContainer(core, at)) scrolls.insert(core->table->handle(at));
    const bool marked = (branches[slot] & ~attachment) == epoch;
    branches[slot] = epoch | (index < visualCount ? visual : interaction);
    if (marked || !knownBranches) continue;
    for (int at = slot; at != root;) {
      const int parent = mountPaintParent(core, at);
      mounts.paintParents.try_emplace(at, parent);
      if (parent == -2) {
        knownBranches = false;
        break;
      }
      if (parent < 0 || (branches[parent] & ~attachment) == epoch) break;
      branches[parent] = epoch;
      at = parent;
    }
  }
  bool foreground = false;
  auto walk = [&](auto&& visit, int slot) -> void {
    if (!live(core, slot)) return;
    if (slot != root) {
      const bool hidden = mountHidden(core, slot);
      mounts.hidden.try_emplace(slot, hidden);
      if (hidden) return;
      const auto kind = branches[slot] ^ epoch;
      if (kind == visual || kind == interaction) {
        order.insert(order.end(), {core->table->handle(slot), kind == interaction && foreground ? 2u : 0u});
        foreground |= kind == visual;
        return;
      }
      if (foreground) {
        // keep native descendants under their canvas as presentation changes.
        if (branches[slot] != epoch) {
          if (knownBranches) {
            int remaining = 16;
            const bool empty = emptyMountBranch(core, slot, remaining);
            mounts.empty.try_emplace(slot, empty);
            if (empty) return;
          }
          const bool unwrap = unwrapMountForeground(core, slot);
          mounts.unwrapped.try_emplace(slot, unwrap);
          if (unwrap) {
            for (int child : paintOrder(slot)) visit(visit, child);
            return;
          }
        }
        order.insert(order.end(), {core->table->handle(slot), 1});
        return;
      }
      // before the first attachment, branches without one contribute no mounts.
      if (knownBranches && (branches[slot] & ~attachment) != epoch) return;
    }
    for (int child : paintOrder(slot)) visit(visit, child);
  };
  if (root >= 0) walk(walk, root);
  *out = order.data(); *count = order.size();
  return PEACH_OK;
}
extern "C" peach_status peach_gpu_layer_acquire(peach_core* core, peach_node node, uint32_t flags,
    WGPUTexture* out) {
  if (!core || !out || (flags & ~uint32_t(PEACH_GPU_LAYER_OPAQUE))) return PEACH_E_INVALID;
  const SurfaceScope scope(core, node);
  if (!scope) return PEACH_E_STALE_HANDLE;
  *out = nullptr;
  const int slot = slotOf(core, node);
  if (slot < 0) return PEACH_E_STALE_HANDLE;
  if (!live(core, slot) || core->table->slot(slot).kind != PEACH_NODE_IMAGE) return PEACH_E_INVALID;
  auto& painter = surfacePaint(core);
  if (!painter.gpu || imageShown(core, slot)) return PEACH_E_STATE;
  const auto* d = core->table->doubles(slot);
  const double scale = core->active->device.scale;
  const auto size = cssStyleCanvasSize(core, slot);
  const auto width = size ? (*size)[0] : static_cast<uint32_t>(std::lround(d[peach_scene::kWidth] * scale));
  const auto height = size ? (*size)[1] : static_cast<uint32_t>(std::lround(d[peach_scene::kHeight] * scale));
  if (!width || !height) return PEACH_E_STATE;
  if (painter.layers.size() <= static_cast<size_t>(slot)) painter.layers.resize(capacity(core));
  *out = peach_core_gpu::acquire(*painter.gpu, painter.layers[slot], width, height, flags & PEACH_GPU_LAYER_OPAQUE);
  return *out ? PEACH_OK : fail(core, PEACH_E_HOST, "gpu layer texture unavailable or the device is lost");
}
extern "C" peach_status peach_gpu_layer_present(peach_core* core, peach_node node) {
  if (!core) return PEACH_E_INVALID;
  const SurfaceScope scope(core, node);
  if (!scope) return PEACH_E_STALE_HANDLE;
  const int slot = slotOf(core, node);
  if (slot < 0) return PEACH_E_STALE_HANDLE;
  auto& layers = surfacePaint(core).layers;
  if (static_cast<size_t>(slot) >= layers.size() || !layers[slot] || !peach_core_gpu::present(*layers[slot]))
    return PEACH_E_STATE;
  painterImage(core, slot);
  paintChanged(core, slot);
  return PEACH_OK;
}
extern "C" peach_status peach_gpu_layer_clear(peach_core* core, peach_node node) {
  const SurfaceScope scope(core, node);
  if (!scope) return PEACH_E_STALE_HANDLE;
  const int slot = slotOf(core, node);
  if (slot < 0) return PEACH_E_STALE_HANDLE;
  auto& layers = surfacePaint(core).layers;
  if (static_cast<size_t>(slot) < layers.size() && layers[slot]) {
    layers[slot].reset();
    painterImage(core, slot);
    paintChanged(core, slot);
  }
  return PEACH_OK;
}
extern "C" peach_status peach_gpu_compose_due(peach_core* core, peach_surface surface, uint32_t* out) {
  const SurfaceScope scope(core, surface);
  if (!scope || !out) return PEACH_E_INVALID;
  auto& painter = surfacePaint(core);
  if (!painter.gpu) return PEACH_E_STATE;
  *out = peach_core_gpu::composeDue(*painter.gpu) ||
      (painter.forwardsLayers && painter.scroll && painter.scrollSourcesChanged);
  return PEACH_OK;
}
extern "C" peach_status peach_gpu_compose(peach_core* core, peach_surface surface, WGPUTexture target,
    double time) {
  const SurfaceScope scope(core, surface);
  if (!scope || !target || !std::isfinite(time)) return PEACH_E_INVALID;
  if (!surfacePaint(core).gpu) return PEACH_E_STATE;
  return peach_core_gpu::compose(*surfacePaint(core).gpu, target, time) ? PEACH_OK
      : fail(core, PEACH_E_HOST, "compose target differs from the surface or the device is lost");
}
extern "C" peach_status peach_gpu_take_transaction(peach_core* core, peach_surface surface,
    int full, peach_gpu_transaction* out) {
  const SurfaceScope scope(core, surface);
  if (!scope || !out) return PEACH_E_INVALID;
  auto& painter = surfacePaint(core);
  if (!painter.gpu) return PEACH_E_STATE;
  static peach_core_gpu::Transaction taken;
  static std::vector<uint32_t> ids;
  static std::vector<WGPUTexture> textures;
  std::array<double, 9> source{peach_composite::kOpScrollContent, double(peach_core_gpu::kScrollBacking)};
  if (painter.scroll) {
    auto& scroll = *painter.scroll;
    const double scale = core->active->device.scale;
    const auto tag = painter.scrollSources.find(scroll.node);
    const double originX = scroll.x - scroll.viewport.contentX;
    const double originY = scroll.y - scroll.viewport.contentY;
    const double tagValue = tag == painter.scrollSources.end() ? 0 : tag->second;
    if (tag != painter.scrollSources.end()) {
      source[2] = tagValue;
      source[3] = scroll.parent;
      source[4] = scale;
      source[5] = originX;
      source[6] = originY;
      source[7] = scroll.width - scroll.viewport.width;
      source[8] = scroll.height - scroll.viewport.height;
    }
    const int slot = slotOf(core, scroll.node);
    if (slot >= 0 && (tagValue || painter.publishedScrollSource[2]) &&
        (full || tagValue != painter.publishedScrollSource[2] ||
         source[3] != painter.publishedScrollSource[3])) {
      const auto* d = core->table->doubles(slot);
      const double tx = std::round(originX - d[peach_scene::kScrollX] * scale);
      const double ty = std::round(originY - d[peach_scene::kScrollY] * scale);
      if (tx != scroll.translatedX || ty != scroll.translatedY) {
        peach_core_gpu::moveScrollBacking(*painter.gpu, scroll.parent, tx, ty);
        scroll.translatedX = tx;
        scroll.translatedY = ty;
      }
    }
  }
  if (!peach_core_gpu::takeTransaction(*painter.gpu, taken, full != 0))
    return fail(core, PEACH_E_HOST, "the gpu device is lost or a layer transaction is malformed");
  const bool beganForwarding = !std::exchange(painter.forwardsLayers, true);
  painter.scrollSourcesChanged = beganForwarding && !painter.scrollSources.empty();
  if (painter.scrollSourcesChanged && core->services.request_frame)
    core->services.request_frame(core->services.user, surface);
  if (painter.scroll && (source[2] || painter.publishedScrollSource[2]) &&
      (full || source != painter.publishedScrollSource))
    taken.ops.insert(taken.ops.end(), source.begin(), source.end());
  painter.publishedScrollSource = source;
  ids.clear();
  textures.clear();
  for (const auto& [id, texture] : taken.backings) {
    ids.push_back(id);
    textures.push_back(texture);
  }
  *out = {taken.ops.data(), taken.ops.size(), ids.data(), textures.data(), ids.size(),
          taken.dropped.data(), taken.dropped.size()};
  return PEACH_OK;
}
extern "C" peach_status peach_gpu_scroll_source(peach_core* core, peach_surface surface,
    peach_node node, uint32_t tag) {
  const SurfaceScope scope(core, surface);
  if (!scope) return PEACH_E_INVALID;
  auto& painter = surfacePaint(core);
  if (!painter.gpu) return PEACH_E_STATE;
  const auto previous = painter.scrollSources.find(node);
  if (!tag) {
    if (previous == painter.scrollSources.end()) return PEACH_OK;
    painter.scrollSources.erase(previous);
    if (painter.lastHostedScroll == node) painter.lastHostedScroll = 0;
  } else {
    const int slot = surfaceSlot(core, node);
    if (slot < 0 || !isScrollContainer(core, slot)) return PEACH_E_INVALID;
    if (previous != painter.scrollSources.end() && previous->second == tag) return PEACH_OK;
    painter.scrollSources.insert_or_assign(node, tag);
  }
  if (painter.forwardsLayers) {
    painter.scrollSourcesChanged = true;
    if (core->services.request_frame) core->services.request_frame(core->services.user, surface);
  }
  return PEACH_OK;
}
extern "C" uint32_t peach_gpu_scroll_projection(peach_core* core, peach_surface surface,
    uint32_t content) {
  const SurfaceScope scope(core, surface);
  if (!scope) return 0;
  const auto& painter = surfacePaint(core);
  if (!painter.forwardsLayers || !painter.scroll || painter.scroll->parent != content) return 0;
  const auto tag = painter.scrollSources.find(painter.scroll->node);
  return tag == painter.scrollSources.end() ? 0 : tag->second;
}
#endif
extern "C" peach_status peach_closure_pixels(peach_core* core, peach_surface surface, const uint8_t** bytes, size_t* len) {
  const SurfaceScope scope(core, surface);
  if (!scope || !bytes || !len) return PEACH_E_INVALID;
#if defined(PEACH_CORE_GPU)
  if (surfacePaint(core).gpu) return PEACH_E_STATE;
#endif
  const auto status = rasterTarget(core);
  if (status != PEACH_OK) return status;
  const auto& pixels = surfacePaint(core).pixels;
  *bytes = static_cast<const uint8_t*>(pixels.addr()); *len = pixels.computeByteSize();
  return PEACH_OK;
}
