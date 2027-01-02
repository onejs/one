#include "text_prepare.h"
#include "../layout/layout.h"
#include "../core/text_record.h"
#include "../core/scene_slots.h"
extern "C" const char16_t* peach_selection_collect(int slot);
extern "C" int peach_is_constrained_memory();
#include "text_geometry.h"
#include "text_input_paint.h"
#include "text_overlay.h"
#include "text_receipt.h"
#include "../core/utf.h"
#include "text_decoration.h"
#include "boundary_policy.h"
#include "../core/node_record_columns.h"
#include "../core/style/style_store.h"
#include "../text/font_extras.h"
#include "../text/metric_policy.h"
#include "../text/paragraph_style.h"
#include "../text/sf_pro_metrics.h"
#include "../pointer_lane.h"
#include "include/core/SkCanvas.h"
#include "include/core/SkColorSpace.h"
#include "include/core/SkData.h"
#include "include/core/SkFont.h"
#include "include/core/SkFontMgr.h"
#include "include/core/SkImage.h"
#include "include/core/SkPictureRecorder.h"
#include "include/core/SkRRect.h"
#include "include/core/SkSurface.h"
#include "include/ports/SkFontMgr_data.h"
#include "modules/skparagraph/include/TypefaceFontProvider.h"
#include "../text/text_ellipsis.h"
#include <algorithm>
#include <list>
#include <hb.h>
#include <hb-ot.h>
#include <unordered_map>
#include "../image/image_cache.h"
#include "../gif/abi.h"
#ifdef PEACH_GUEST
#include "../text/font_policy.h"
#elif defined(__EMSCRIPTEN__)
#include "../core/host_import.h"
PEACH_LEGACY_HOST_IMPORT(int, peach_host_rasterize_emoji,
                         (const char16_t* text, int len, int strike, uint8_t* dst, int dstCap),
                         (text, len, strike, dst, dstCap))
#elif defined(SK_BUILD_FOR_MAC)
#include "include/ports/SkCFObject.h"
#include <CoreText/CoreText.h>

// perf: draw only the requested strike into the shared emoji cache. opening the
// entire system face through HarfBuzz would retain it for the life of the app.
extern "C" int peach_host_rasterize_emoji(const char16_t* text, int len, int strike, uint8_t* dst, int dstCap) {
    const auto drawn = SkImageInfo::Make(strike, strike, kRGBA_8888_SkColorType, kPremul_SkAlphaType, SkColorSpace::MakeSRGB());
    if (dstCap != int(drawn.computeMinByteSize())) return 0;
    auto pixels = SkData::MakeZeroInitialized(size_t(dstCap));
    const sk_cfp<CGColorSpaceRef> space(CGColorSpaceCreateWithName(kCGColorSpaceSRGB));
    const sk_cfp<CGContextRef> context(CGBitmapContextCreate(pixels->writable_data(), strike, strike, 8,
        drawn.minRowBytes(), space.get(), kCGImageAlphaPremultipliedLast));
    const sk_cfp<CTFontRef> font(CTFontCreateWithName(CFSTR("Apple Color Emoji"), strike, nullptr));
    if (!context || !font) return 0;
    const sk_cfp<CFStringRef> chars(CFStringCreateWithCharactersNoCopy(nullptr,
        reinterpret_cast<const UniChar*>(text), len, kCFAllocatorNull));
    const sk_cfp<CFMutableAttributedStringRef> run(CFAttributedStringCreateMutable(nullptr, 0));
    CFAttributedStringReplaceString(run.get(), CFRangeMake(0, 0), chars.get());
    CFAttributedStringSetAttribute(run.get(), CFRangeMake(0, len), kCTFontAttributeName, font.get());
    const sk_cfp<CTLineRef> line(CTLineCreateWithAttributedString(run.get()));
    const auto bounds = CTLineGetImageBounds(line.get(), context.get());
    if (CGRectIsEmpty(bounds)) return 0;
    CGContextSetTextPosition(context.get(), std::round(strike / 2.0 - CGRectGetMidX(bounds)),
                            std::round(strike / 2.0 - CGRectGetMidY(bounds)));
    CTLineDraw(line.get(), context.get());
    return SkPixmap(drawn, pixels->data(), drawn.minRowBytes())
        .readPixels(drawn.makeAlphaType(kUnpremul_SkAlphaType), dst, drawn.minRowBytes());
}
#endif

namespace peach_paint { bool paintClips(int slot); }

namespace peach_text_prepare {
namespace {
using namespace peach_text;
using namespace peach_paint;
using peach_paragraph_program::Color;
void color(double* out, Color color) {
    out[0] = color.r; out[1] = color.g; out[2] = color.b; out[3] = color.a;
}

// a grapheme as its face shapes it: a modifier or ZWJ sequence is the one
// ligature glyph the font maps it to, as Core Text draws it. positions are at
// `size` from the pen on the baseline
struct ShapedEmoji {
    std::vector<SkGlyphID> glyphs;
    std::vector<SkPoint> positions;
    double advance = 0, cellWidth = 0, cellCenterY = 0;
};

struct HarfBuzzFace {
    sk_sp<const SkData> bytes;
    hb_face_t* face = nullptr;
    hb_font_t* font = nullptr;
    unsigned upem = 0;
    bool iosCellReady = false;
    bool hasIosCell = false;
    double cellWidthUnits = 0;
    double cellCenterYUnits = 0;

    HarfBuzzFace() = default;
    HarfBuzzFace(const HarfBuzzFace&) = delete;
    HarfBuzzFace& operator=(const HarfBuzzFace&) = delete;
    ~HarfBuzzFace() {
        if (font) hb_font_destroy(font);
        if (face) hb_face_destroy(face);
    }
};

std::unordered_map<SkTypefaceID, HarfBuzzFace>& harfBuzzFaces() {
    static thread_local std::unordered_map<SkTypefaceID, HarfBuzzFace> faces;
    return faces;
}

HarfBuzzFace* harfBuzzFace(const SkTypeface& typeface) {
    auto& held = harfBuzzFaces()[typeface.uniqueID()];
    if (held.font) return &held;
    if (held.face) return nullptr;
    int index = 0;
    const auto stream = typeface.openStream(&index);
    if (!stream || !stream->hasLength()) return nullptr;
    held.bytes = stream->getData();
    if (!held.bytes) held.bytes = SkData::MakeFromStream(stream.get(), stream->getLength());
    if (!held.bytes) return nullptr;
    auto* blob = hb_blob_create(static_cast<const char*>(held.bytes->data()),
        static_cast<unsigned>(held.bytes->size()), HB_MEMORY_MODE_READONLY, nullptr, nullptr);
    held.face = hb_face_create(blob, static_cast<unsigned>(index));
    hb_blob_destroy(blob);
    held.upem = held.face ? hb_face_get_upem(held.face) : 0;
    if (!held.face || !held.upem) return nullptr;
    held.font = hb_font_create(held.face);
    if (!held.font) return nullptr;
    hb_ot_font_set_funcs(held.font);
    hb_font_set_scale(held.font, int(held.upem) * 64, int(held.upem) * 64);
    return &held;
}

ShapedEmoji shapeEmoji(const SkTypeface& typeface, std::u16string_view text, double size, bool ios) {
    ShapedEmoji out;
    auto* face = harfBuzzFace(typeface);
    if (!face || text.empty() || !std::isfinite(size) || !(size > 0)) return out;
    const double unit = size / (double(face->upem) * 64);
    if (ios) {
        // the full-cell face locates the artwork independently of typographic line spacing.
        if (!face->iosCellReady) {
            face->iosCellReady = true;
            hb_codepoint_t reference;
            hb_glyph_extents_t box;
            if (hb_font_get_nominal_glyph(face->font, U'😀', &reference) &&
                hb_font_get_glyph_extents(face->font, reference, &box)) {
                face->hasIosCell = true;
                face->cellWidthUnits = hb_font_get_glyph_h_advance(face->font, reference);
                face->cellCenterYUnits = box.y_bearing + box.height * 0.5;
            }
        }
        if (face->hasIosCell) {
            out.cellWidth = face->cellWidthUnits * unit;
            out.cellCenterY = face->cellCenterYUnits * unit;
        }
    }
    struct HarfBuzzBuffer {
        hb_buffer_t* raw = hb_buffer_create();
        ~HarfBuzzBuffer() { if (raw) hb_buffer_destroy(raw); }
    };
    static thread_local HarfBuzzBuffer buffer;
    if (!buffer.raw) return out;
    hb_buffer_reset(buffer.raw);
    hb_buffer_add_utf16(buffer.raw, reinterpret_cast<const uint16_t*>(text.data()), int(text.size()), 0,
        int(text.size()));
    hb_buffer_guess_segment_properties(buffer.raw);
    hb_shape(face->font, buffer.raw, nullptr, 0);
    unsigned count = 0;
    const auto* info = hb_buffer_get_glyph_infos(buffer.raw, &count);
    const auto* positions = hb_buffer_get_glyph_positions(buffer.raw, nullptr);
    double x = 0;
    for (unsigned at = 0; at < count; ++at) {
        out.glyphs.push_back(static_cast<SkGlyphID>(info[at].codepoint));
        out.positions.push_back({float(x + positions[at].x_offset * unit), float(-positions[at].y_offset * unit)});
        x += positions[at].x_advance * unit;
    }
    out.advance = x;
    return out;
}

double emojiRasterBaseline(double size, double cell, double dpr, bool bitmap) {
    // Core Text positions the bottom of the strike and rounds its height independently.
    if (bitmap) return std::round(cell * dpr) / dpr + size * 0.35 - cell / 2;
    return std::round((cell / 2 + size * 0.35) * dpr) / dpr;
}

sk_sp<SkImage> rasterizeIosEmoji(sk_sp<SkTypeface> face, std::u16string_view text, double size,
                                  double dpr, bool system, bool bitmap, double& origin, double& baseline) {
    if (!face || !std::isfinite(size) || !(size > 0) || !std::isfinite(dpr) || !(dpr > 0))
        return nullptr;
    std::u16string drawable(text);
    std::erase(drawable, u'\ufe0e');
    std::erase(drawable, u'\ufe0f');
    auto run = shapeEmoji(*face, drawable, size, true);
    if (!(run.cellWidth > 0)) return nullptr;
    const double nativeCell = iosEmojiMetrics(size, false).ascent;
    const double height = std::round(nativeCell * dpr), cell = height / dpr;
    const double fit = cell / run.cellWidth;
    const double advance = run.advance * fit;
    const double width = std::ceil(advance * dpr);
    if (!(width >= 1 && width <= 4096 && height >= 1 && height <= 4096)) return nullptr;
    const auto info = bitmap
        ? SkImageInfo::Make(width, height, kRGBA_8888_SkColorType, kUnpremul_SkAlphaType, SkColorSpace::MakeSRGB())
        : SkImageInfo::MakeN32Premul(width, height);
    auto surface = SkSurfaces::Raster(info);
    if (!surface) return nullptr;
    auto* canvas = surface->getCanvas();
    canvas->clear(SK_ColorTRANSPARENT);
    canvas->scale(dpr, dpr);
    for (auto& position : run.positions) position.scale(float(fit));
    const SkFont font(std::move(face), size * fit);
    SkPaint paint;
    paint.setAntiAlias(true);
    canvas->drawGlyphs(run.glyphs, run.positions,
        {float((width / dpr - advance) / 2), float(cell / 2 + run.cellCenterY * fit)}, font, paint);
    origin = (width / dpr - cell) / 2 - iosEmojiGlyphBearing(size, system);
    baseline = emojiRasterBaseline(size, nativeCell, dpr, bitmap);
    return surface->makeImageSnapshot();
}

#if defined(__EMSCRIPTEN__) || defined(PEACH_GUEST) || defined(SK_BUILD_FOR_MAC)
sk_sp<SkImage> rasterizeHostIosEmoji(std::u16string_view text, double size, double dpr,
                                     bool system, bool bitmap, double* rasterOut) {
    if (!(size > 0) || !std::isfinite(size) || !(dpr > 0) || !std::isfinite(dpr) || text.empty())
        return nullptr;
    const double cellSize = iosEmojiMetrics(size, false).ascent;
    const double scaledCell = std::round(cellSize * dpr);
    if (!std::isfinite(scaledCell) || scaledCell < 1 || scaledCell > 4096) return nullptr;
    const int cellPixels = static_cast<int>(scaledCell);
    // ios color emoji ships 40, 64, 96 and 160 ppem sbix strikes.
    const int strike = cellPixels <= 40 ? 40 : cellPixels <= 64 ? 64 : cellPixels <= 96 ? 96 : 160;
    const size_t byteCount = size_t(strike) * size_t(strike) * 4;
#ifdef PEACH_GUEST
    auto bytes = guestEmojiStrike(text, strike);
    if (bytes.size() != byteCount) return nullptr;
    auto pixels = SkData::MakeWithCopy(bytes.data(), bytes.size());
#else
    auto pixels = SkData::MakeUninitialized(byteCount);
    if (!pixels) return nullptr;
    if (!peach_host_rasterize_emoji(text.data(), int(text.size()), strike,
                                    static_cast<uint8_t*>(pixels->writable_data()), int(byteCount))) {
        return nullptr;
    }
#endif
    const auto info = SkImageInfo::Make(strike, strike, kRGBA_8888_SkColorType,
                                        kUnpremul_SkAlphaType, SkColorSpace::MakeSRGB());
    auto img = SkImages::RasterFromData(info, std::move(pixels), size_t(strike) * 4);
    if (!img) return nullptr;
    const double rasterScale = (dpr * double(strike)) / double(cellPixels);
    const double originX = -iosEmojiGlyphBearing(size, system);
    const double baseline = emojiRasterBaseline(size, cellSize, dpr, bitmap);
    const double r[] = {peach::pointerLane(img.get()), 0, 0, double(strike),
                        double(strike), originX, baseline, rasterScale};
    std::copy(std::begin(r), std::end(r), rasterOut);
    return img;
}
#endif

#ifdef PEACH_GUEST
struct EmojiRaster {
    std::u16string text;
    double size, dpr, origin, baseline, rasterScale;
    bool system, bitmap;
    sk_sp<SkImage> image;
};

sk_sp<SkImage> rasterizeGuestFace(std::u16string_view text, double size, double dpr,
                                  bool system, bool bitmap, double& origin, double& baseline) {
    bool flag;
    const auto* family = guestEmojiFamily(text, flag);
    if (!family) return nullptr;
    const double cellSize = iosEmojiMetrics(size, false).ascent;
    const double cell = std::round(cellSize * dpr) / dpr;
    if (!(cell >= 1 / dpr) || cell * dpr > 4096) return nullptr;
    const auto fonts = guestFontCollection();
    if (!fonts) return nullptr;
    sk_sp<SkImage> image;
    if (!flag) {
        auto faces = fonts->findTypefaces({SkString(family)}, SkFontStyle());
        if (faces.empty()) return nullptr;
        image = rasterizeIosEmoji(std::move(faces.front()), text, size, dpr, system, bitmap, origin, baseline);
    } else {
        peach_paragraph_program::ParagraphStyle style;
        style.textStyle.fontSize = bitmap ? size : cell;
        style.textStyle.families = {family};
        peach_paragraph_program::Writer builder(style);
        builder.addText(peach::utf8(text));
        const auto& program = builder.finish();
        auto paragraph = buildProgram(fonts, program.data(), program.size());
        if (!paragraph) return nullptr;
        paragraph->layout(kNoLineBreakLayoutWidth);
        const double advance = paragraph->getMaxIntrinsicWidth();
        const int padding = bitmap ? 2 : 0;
        const double width = std::ceil(advance * dpr) + padding;
        const double height = std::ceil(paragraph->getHeight() * dpr) + padding;
        if (!(width >= 1 && width <= 4096 && height >= 1 && height <= 4096)) return nullptr;
        const auto info = bitmap
            ? SkImageInfo::Make(width, height, kRGBA_8888_SkColorType, kUnpremul_SkAlphaType, SkColorSpace::MakeSRGB())
            : SkImageInfo::MakeN32Premul(width, height);
        auto surface = SkSurfaces::Raster(info);
        if (!surface) return nullptr;
        auto* canvas = surface->getCanvas();
        canvas->clear(SK_ColorTRANSPARENT);
        canvas->scale(dpr, dpr);
        if (bitmap) {
            origin = 1 / dpr;
            baseline = paragraph->getAlphabeticBaseline() + origin;
            paragraph->paint(canvas, origin, origin);
        } else {
            origin = (width / dpr - cell) / 2 - iosEmojiGlyphBearing(size, system);
            baseline = (height / dpr - cell) / 2 + emojiRasterBaseline(size, cellSize, dpr, false);
            paragraph->paint(canvas, (width / dpr - advance) / 2, 0);
        }
        image = surface->makeImageSnapshot();
    }
    return image;
}

sk_sp<SkImage> resolveGuestEmoji(std::u16string_view text, double size, double dpr,
                                 bool system, bool bitmap, double* raster) {
    if (!(size > 0) || !std::isfinite(size) || !(dpr > 0) || !std::isfinite(dpr)) return nullptr;
    static thread_local std::list<EmojiRaster> cache;
    static thread_local size_t pixels = 0;
    auto held = std::find_if(cache.begin(), cache.end(), [&](const auto& entry) {
        return entry.size == size && entry.dpr == dpr && entry.system == system &&
            entry.bitmap == bitmap && entry.text == text;
    });
    if (held == cache.end()) {
        auto image = rasterizeHostIosEmoji(text, size, dpr, system, bitmap, raster);
        if (!image) {
            image = rasterizeGuestFace(text, size, dpr, system, bitmap, raster[5], raster[6]);
            raster[7] = dpr;
        }
        if (!image) return nullptr;
        pixels += size_t(image->width()) * image->height();
        cache.push_front({std::u16string(text), size, dpr, raster[5], raster[6], raster[7], system, bitmap, std::move(image)});
        constexpr size_t pixelBudget = 8 * 1024 * 1024;
        while (cache.size() > 512 || (pixels > pixelBudget && cache.size() > 1)) {
            const auto& oldest = cache.back().image;
            pixels -= size_t(oldest->width()) * oldest->height();
            cache.pop_back();
        }
    } else {
        cache.splice(cache.begin(), cache, held);
    }
    const auto& entry = cache.front();
    const double result[] = {peach::pointerLane(entry.image.get()), 0, 0, double(entry.image->width()),
            double(entry.image->height()), entry.origin, entry.baseline, entry.rasterScale};
    std::copy(std::begin(result), std::end(result), raster);
    return entry.image;
}
#else
struct BrowserEmojiRaster {
    std::u16string text;
    double size = 0;
    double dpr = 0;
    bool system = false;
    bool hasImage = false;
    double raster[8]{};
    sk_sp<SkImage> image;
};

struct BrowserEmojiCache {
    std::list<BrowserEmojiRaster> entries;
    size_t pixels = 0;
    sk_sp<SkTypeface> rasterTypeface;
    sk_sp<skia::textlayout::FontCollection> flagsCollection;
};

BrowserEmojiCache& browserEmojiCache() {
    static BrowserEmojiCache cache;
    return cache;
}

sk_sp<SkImage> rasterizeBundledEmoji(const BrowserEmojiCache& cache, std::u16string_view text,
                                     double size, double dpr, bool system, double* rasterOut) {
    if (!(size > 0) || !std::isfinite(size) || !(dpr > 0) || !std::isfinite(dpr)) return nullptr;
    if (cache.flagsCollection && hasRegionalIndicator(text)) {
        peach_paragraph_program::ParagraphStyle style;
        style.textStyle.fontSize = size;
        style.textStyle.families = {"Peach Emoji Flags"};
        peach_paragraph_program::Writer builder(style);
        builder.addText(peach::utf8(text));
        const auto& program = builder.finish();
        auto paragraph = buildProgram(cache.flagsCollection, program.data(), program.size());
        if (!paragraph) return nullptr;
        paragraph->layout(kNoLineBreakLayoutWidth);
        const double rawW = std::ceil(paragraph->getMaxIntrinsicWidth() * dpr) + 2;
        const double rawH = std::ceil(paragraph->getHeight() * dpr) + 2;
        if (!std::isfinite(rawW) || !std::isfinite(rawH) || rawW < 1 || rawW > 4096 || rawH < 1 || rawH > 4096)
            return nullptr;
        const int w = static_cast<int>(rawW);
        const int h = static_cast<int>(rawH);
        auto surface = SkSurfaces::Raster(SkImageInfo::MakeN32Premul(w, h));
        if (!surface) return nullptr;
        const double originX = 1.0 / dpr;
        std::vector<skia::textlayout::LineMetrics> lines;
        paragraph->getLineMetrics(lines);
        const double baseline = (lines.empty() ? 0.0 : lines[0].fBaseline) + originX;
        auto* canvas = surface->getCanvas();
        canvas->clear(SK_ColorTRANSPARENT);
        canvas->scale(dpr, dpr);
        paragraph->paint(canvas, originX, originX);
        auto img = surface->makeImageSnapshot();
        if (!img) return nullptr;
        const double r[] = {peach::pointerLane(img.get()), 0, 0, double(img->width()),
                            double(img->height()), originX, baseline, dpr};
        std::copy(std::begin(r), std::end(r), rasterOut);
        return img;
    }
    if (!cache.rasterTypeface) return nullptr;
    if (!textPlatform().android) {
        double origin, baseline;
        auto img = rasterizeIosEmoji(cache.rasterTypeface, text, size, dpr, system, false, origin, baseline);
        if (!img) return nullptr;
        const double r[] = {peach::pointerLane(img.get()), 0, 0, double(img->width()),
                            double(img->height()), origin, baseline, dpr};
        std::copy(std::begin(r), std::end(r), rasterOut);
        return img;
    }
    SkFont font(cache.rasterTypeface, size);
    std::u16string drawable(text);
    std::erase(drawable, u'\ufe0e');
    std::erase(drawable, u'\ufe0f');
    auto shaped = shapeEmoji(*cache.rasterTypeface, drawable, size, false);
    std::vector<SkRect> bounds(shaped.glyphs.size());
    font.getBounds(shaped.glyphs, bounds, nullptr);
    double left = 0, top = 0, right = 0, bottom = 0;
    for (size_t i = 0; i < shaped.glyphs.size(); ++i) {
        left = std::min(left, double(shaped.positions[i].fX + bounds[i].fLeft));
        top = std::min(top, double(bounds[i].fTop));
        right = std::max(right, double(shaped.positions[i].fX + bounds[i].fRight));
        bottom = std::max(bottom, double(bounds[i].fBottom));
    }
    const double originX = (1.0 - std::floor(left * dpr)) / dpr;
    const double baseline = (1.0 - std::floor(top * dpr)) / dpr;
    const double rawW = std::ceil((originX + right) * dpr) + 1;
    const double rawH = std::ceil((baseline + bottom) * dpr) + 1;
    if (!std::isfinite(rawW) || !std::isfinite(rawH) || rawW < 1 || rawW > 4096 || rawH < 1 || rawH > 4096)
        return nullptr;
    const int surfW = static_cast<int>(rawW);
    const int surfH = static_cast<int>(rawH);
    auto surface = SkSurfaces::Raster(SkImageInfo::MakeN32Premul(surfW, surfH));
    if (!surface) return nullptr;
    SkPaint paint;
    paint.setAntiAlias(true);
    paint.setColor(SK_ColorBLACK);
    auto* canvas = surface->getCanvas();
    canvas->clear(SK_ColorTRANSPARENT);
    canvas->scale(dpr, dpr);
    canvas->drawGlyphs(shaped.glyphs, shaped.positions, {float(originX), float(baseline)}, font, paint);
    auto img = surface->makeImageSnapshot();
    if (!img) return nullptr;
    const double r[] = {peach::pointerLane(img.get()), 0, 0, double(img->width()),
                        double(img->height()), originX, baseline, dpr};
    std::copy(std::begin(r), std::end(r), rasterOut);
    return img;
}

bool resolveBrowserEmoji(int slot, const double* emojiReq, double dpr, double* rasterOut,
                         sk_sp<SkImage>& imageOut) {
    const double size = emojiReq[2];
    const bool system = emojiReq[3] != 0;
    const auto* ptr = peach::lanePointer<char16_t>(emojiReq[4]);
    const size_t len = std::isfinite(emojiReq[5]) && emojiReq[5] > 0 && emojiReq[5] <= 256
        ? static_cast<size_t>(emojiReq[5]) : 0;
    if (!ptr || !len) {
        imageOut.reset();
        return true;
    }
    const std::u16string_view text(ptr, len);
    auto& cache = browserEmojiCache();
    auto held = std::find_if(cache.entries.begin(), cache.entries.end(), [&](const auto& entry) {
        return entry.size == size && entry.dpr == dpr && entry.system == system &&
               entry.text == text;
    });
    if (held == cache.entries.end()) {
        double raster[8]{};
        sk_sp<SkImage> image;
#if (defined(__EMSCRIPTEN__) || defined(SK_BUILD_FOR_MAC)) && !defined(PEACH_GUEST)
        if (!textPlatform().android) {
            image = rasterizeHostIosEmoji(text, size, dpr, system, false, raster);
        }
#endif
        if (!image) {
            const bool regional = hasRegionalIndicator(text);
            // a host without its own emoji rasterizer loads the color face on first use and
            // holds this text until it arrives, so no frame draws without the emoji
            if ((regional ? !cache.flagsCollection : !cache.rasterTypeface) &&
                peach_text::requestColorEmojiFonts(text))
                return false;
            const bool useBundledFlags = cache.flagsCollection && regional;
            // the flags face holds PNG strikes, decoded by the demand-loaded codec module
            if (useBundledFlags && !peach_gif_require_picture_decoder()) return false;
            if (useBundledFlags || cache.rasterTypeface) {
                image = rasterizeBundledEmoji(cache, text, size, dpr, system, raster);
            }
        }
        BrowserEmojiRaster entry{};
        entry.text = std::u16string(text);
        entry.size = size;
        entry.dpr = dpr;
        entry.system = system;
        entry.hasImage = static_cast<bool>(image);
        std::copy(std::begin(raster), std::end(raster), entry.raster);
        entry.image = std::move(image);
        if (entry.image) {
            cache.pixels += size_t(entry.image->width()) * size_t(entry.image->height());
        }
        cache.entries.push_front(std::move(entry));
        const bool constrained = peach_is_constrained_memory() != 0;
        const size_t maxEntries = constrained ? 128 : 512;
        const size_t pixelBudget = constrained ? 2 * 1024 * 1024 : 8 * 1024 * 1024;
        while (cache.entries.size() > maxEntries || (cache.pixels > pixelBudget && cache.entries.size() > 1)) {
            const auto& oldest = cache.entries.back().image;
            if (oldest) cache.pixels -= size_t(oldest->width()) * size_t(oldest->height());
            cache.entries.pop_back();
        }
    } else {
        cache.entries.splice(cache.entries.begin(), cache.entries, held);
    }
    const auto& entry = cache.entries.front();
    if (!entry.hasImage || !entry.image) {
        imageOut.reset();
        return true;
    }
    std::copy(std::begin(entry.raster), std::end(entry.raster), rasterOut);
    rasterOut[0] = peach::pointerLane(entry.image.get());
    imageOut = entry.image;
    return true;
}
#endif
bool compressed(const ParagraphInputs& in, skia::textlayout::Paragraph* paragraph, const std::vector<TextRange>& emoji) {
    IosBaselineInputs facts{};
    const auto& style = in.style;
    const std::string family = style.fontFamily.value_or("");
    const bool system = fontRegistry().system(family, false);
    const auto metrics = fontRegistry().metrics(family, style.fontWeight ? std::optional<double>(style.fontWeight) : std::nullopt,
            style.hasFontStyle ? std::optional<bool>(style.italic) : std::nullopt, false);
    std::vector<skia::textlayout::LineMetrics> lines;
    paragraph->getLineMetrics(lines);
    facts.flags = (style.swiftUIText ? kSwiftUIText : 0) | (style.uikitLabel ? kUikitLabel : 0) |
            (style.coreTextLine ? kCoreTextLine : 0) | (style.lineHeight ? kStyleLineHeight : 0) |
            (system ? kSystemFont : 0) |
            (std::any_of(emoji.begin(), emoji.end(), [&](const auto& range) {
                return range.start < (lines.empty() ? 0 : lines[0].fEndExcludingWhitespaces);
            }) ? kFirstLineHasEmoji : 0);
    facts.fontSize = in.fontSize;
    facts.paragraphLineHeight = in.lineHeight.height.value_or(NAN);
    facts.styleAscender = metrics ? metrics->ascender : NAN;
    facts.styleDescender = metrics ? metrics->descender : NAN;
    facts.styleUnitsPerEm = metrics ? metrics->unitsPerEm : NAN;
    return std::isfinite(iosCompressedTextKitBaseline(facts));
}
std::array<double,15> geometryInputs(int slot, const ParagraphInputs& inputs, double width, double height,
        double layoutWidth, bool fits, bool isCompressed) {
    namespace g = peach_text_paint;
    const auto& style = inputs.style;
    const auto direction = paragraphDirection(style.writingDirection);
    const bool apple = textPlatform().appleText();
    const int parent = policyParent(slot);
    const int inputOwner = ((nodeFacts(slot).flags & kNodeTextInput) || nodeProps(slot).get("_isTextInput").truthy())
            ? slot
            : (parent >= 0 && ((nodeFacts(parent).flags & kNodeTextInput) || nodeProps(parent).get("_isTextInput").truthy())
                    ? parent : -1);
    const bool input = inputOwner >= 0;
    // a text view's own box clips its text. a line-limited field relies on the text's clip
    const bool textView = policyStyle(slot,"_textViewBlock").truthy();
    const bool multiline = input && ((textView && paintClips(inputOwner)) || nodeProps(inputOwner).get("multiline").truthy());
    const int flags = (style.coreTextLine ? g::kCoreText : 0) | (style.swiftUIText ? g::kSwiftUI : 0) |
            (policyStyle(slot,"_textBackingRaster").truthy() ? g::kBacking : 0) |
            (policyStyle(slot,"_swiftUIPickerValue").truthy() ? g::kPicker : 0) |
            (apple ? g::kCoreGlyphs : 0) | (direction == 0u ? g::kRtl : 0) |
            (!inputs.text.empty() ? g::kText : 0) |
            (inputs.numberOfLines == 1 && inputs.ellipsize == Ellipsis::clip ? g::kClipLine : 0) |
            (style.fieldLine ? g::kField : 0) | (!apple ? g::kInputPadding : 0) |
            (multiline ? g::kMultiline : 0) |
            (input ? g::kInput : 0) | (textView ? g::kTextView : 0) |
            (fits ? g::kFit : 0) | (isCompressed ? g::kCompressed : 0) |
            (inputs.clipToHostBounds ? g::kHostClip : 0) |
            (inputs.swiftPlaceholder ? g::kSwiftPlaceholder : 0) |
            (style.uikitLabel ? g::kLabel : 0) |
            (apple && !input && !style.swiftUIText && !style.coreTextLine && inputs.numberOfLines == 1
                    ? g::kTextKitLine : 0) |
            (inputs.numberOfLines > 0 && inputs.ellipsize == Ellipsis::clip && !style.exactLineHeight ? g::kOverflowLines : 0);
    return {double(flags),width,height,layoutWidth,inputs.rasterScale,inputs.pad.left,inputs.pad.top,inputs.offsetY,
            inputs.letterSpacing,double(paragraphAlignment(style.textAlign, direction)),0,0,0,0,0};
}

sk_sp<SkPicture> placeholderUnderlay(const BuiltParagraph& built, const ParagraphInputs& inputs, double width) {
    std::vector<skia::textlayout::LineMetrics> lines;
    if (built.attributed) lines = built.attributed->lines();
    else built.paragraph->getLineMetrics(lines);
    // swiftui fills the cap-height box of every shaped placeholder line, to the full width where the text goes on.
    const auto& ink = inputs.style.color;
    SkPaint paint;
    paint.setColor4f({ink.r, ink.g, ink.b, ink.a * 0.16f});
    paint.setAntiAlias(true);
    const double capHeight = inputs.fontSize * sf::kCapHeightRatio;
    const bool cut = !built.text.empty() && built.text.back() == 0x2026;
    std::vector<SkRRect> bars;
    bars.reserve(lines.size());
    SkRect bounds = SkRect::MakeEmpty();
    for (const auto& line : lines) {
        if (line.fWidth <= 0) continue;
        const bool goesOn = &line != &lines.back() || cut;
        const bool full = goesOn && width > line.fWidth;
        const double baseline = std::round((line.fBaseline + inputs.offsetY) * inputs.rasterScale) / inputs.rasterScale;
        const auto rect = SkRect::MakeXYWH(full ? 0 : line.fLeft, baseline - capHeight,
                                          full ? width : line.fWidth, capHeight);
        const float radius = std::min(capHeight * 0.194, line.fWidth / 2);
        bars.push_back(SkRRect::MakeRectXY(rect, radius, radius));
        bounds.join(rect);
    }
    if (bars.empty()) return nullptr;
    SkPictureRecorder recorder;
    auto* canvas = recorder.beginRecording(bounds);
    for (const auto& bar : bars) canvas->drawRRect(bar, paint);
    return recorder.finishRecordingAsPicture();
}

}
#ifdef PEACH_GUEST
sk_sp<SkImage> rasterizeGuestBitmapEmoji(std::u16string_view text, double size, double dpr,
                                       bool system, double* raster) {
    return resolveGuestEmoji(text, size, dpr, system, true, raster);
}
#else
extern "C" void peach_text_clear_browser_emoji_cache() {
    auto& cache = browserEmojiCache();
    cache.entries.clear();
    cache.pixels = 0;
    harfBuzzFaces().clear();
}

extern "C" void peach_text_set_browser_emoji_font(const uint8_t* bytes, size_t len, bool isFlags) {
    auto& cache = browserEmojiCache();
    cache.entries.clear();
    cache.pixels = 0;
    if (!isFlags) harfBuzzFaces().clear();
    if (!bytes || !len) {
        if (isFlags) cache.flagsCollection.reset();
        else cache.rasterTypeface.reset();
        return;
    }
    auto data = SkData::MakeWithCopy(bytes, len);
    auto mgr = SkFontMgr_New_Custom_Data({&data, 1});
    sk_sp<SkTypeface> face = mgr ? mgr->makeFromData(data) : nullptr;
    if (isFlags) {
        if (!face) {
            cache.flagsCollection.reset();
            return;
        }
        auto provider = sk_make_sp<skia::textlayout::TypefaceFontProvider>();
        provider->registerTypeface(std::move(face), SkString("Peach Emoji Flags"));
        auto col = sk_make_sp<skia::textlayout::FontCollection>();
        col->setDefaultFontManager(std::move(provider));
        col->enableFontFallback();
        cache.flagsCollection = std::move(col);
        peach_gif_require_picture_decoder();
    } else {
        cache.rasterTypeface = std::move(face);
    }
}
#endif
std::array<double,15> geometry(int slot, const double* data) {
    auto inputs = paragraphInputs(slot,data[4]);
    inputs.offsetY = data[3];
    const bool attributed = data[6] != 0;
    bool isCompressed = false;
    if (!attributed && textPlatform().appleText()) {
        RunPersonality personality;
        personality.nativeEmojiBitmaps = true;
        personality.scale = data[4];
        int status = 0;
        isCompressed = compressed(inputs,peach::lanePointer<skia::textlayout::Paragraph>(data[5]),
                emojiGraphemes(inputs.text,personality,status));
    }
    return geometryInputs(slot,inputs,data[0],data[1],data[2],data[7] != 0,isCompressed);
}
bool hasOverlays(int slot) {
    const auto root = typography(slot,slot);
    const bool nested = hasNestedText(slot);
    const auto text = transformText(peach_selection_collect(slot),root.textTransform);
    const auto decorated = [&](const Typography& style) {
        return strokesDecoration(style) || drawsSwiftUIDecoration(root,style) ||
                drawsTextKitUnderline(root,style) || (nested && style.textKitCodeBackground);
    };
    if (decorated(root) || !peach_text_overlay::symbols(text.data(),text.size()).empty()) return true;
    RunPersonality personality;
    personality.android = textPlatform().android;
    personality.nativeEmojiBitmaps = !personality.android;
    personality.scale = textPlatform().scale;
    int status = 0;
    if (personality.nativeEmojiBitmaps && !emojiGraphemes(text,personality,status).empty()) return true;
    bool result = false;
    NestedWalk walk;
    walk.run = [&](const NestedRun& run) { result |= decorated(run.typography); };
    walkNested(slot,walk);
    return result;
}
uintptr_t Plan::pointer() const {
    return reinterpret_cast<uintptr_t>(built.attributed ? static_cast<void*>(built.attributed.get()) : built.paragraph.get());
}
double Plan::paragraphHeight() const {
    return built.attributed ? built.attributed->height() : built.paragraph->getHeight();
}
bool Plan::prepare(int slot, double dpr, double boxWidth) {
    using namespace peach_text;
    TypographyCacheScope typographyCache;
    inputs = paragraphInputs(slot, dpr);
    const int focusOwner = peach_text_input::isField(slot) ? slot : policyParent(slot);
    if (inputs.text.empty() && !inputs.hasNestedText && !peach_text_input::isFocused(focusOwner)) return false;
    width = boxWidth - inputs.pad.left - inputs.pad.right;
    height = std::max(0.0, inputs.height - inputs.pad.top - inputs.pad.bottom);
    if (!fontCollection()) return false;
    const auto* result = ensureParagraph(slot, width, inputs);
    if (!result || (!result->paragraph && !result->attributed)) return false;
    built = *result;
    const auto& style = inputs.style;
    const bool apple = textPlatform().appleText();
    const auto& props = nodeProps(slot);
    if (apple && dpr > 0 && inputs.lineHeight.hasExplicitLineHeight && inputs.lineHeight.height && style.systemFont &&
        props.get("_isTextInput").truthy() && !props.get("multiline").truthy()) {
        std::vector<skia::textlayout::LineMetrics> lines;
        if (built.attributed) lines = built.attributed->lines();
        else built.paragraph->getLineMetrics(lines);
        if (!lines.empty())
            inputs.offsetY = iosFieldLineBaseline(inputs.fontSize, *inputs.lineHeight.height, height, dpr) -
                             lines.front().fBaseline;
    // ios uitextfield snaps its vertically centered line fragment to the view pixel scale
    } else if (style.textAlignVertical == 3) {
        double centered = std::max(0.0, height - paragraphHeight()) / 2;
        if (apple && dpr > 0) centered = std::round(centered * dpr) / dpr;
        inputs.offsetY += centered;
    } else if (style.textAlignVertical == 2) {
        inputs.offsetY += std::max(0.0, height - paragraphHeight());
    }
    geometry = geometryInputs(slot, inputs, width, height, built.layoutWidth, built.textKitFit.has_value(),
            !built.attributed && apple && compressed(inputs,built.paragraph.get(),built.emoji));
    overlayFlags = (apple && !style.swiftUIText ? 1 : 0) | (style.coreTextLine ? 2 : 0);
    emojis.clear(); symbols.clear(); runs.clear(); markers.clear();
    if (markerParagraph != pointer() || markerKey != inputs.key) {
        markerParagraph = pointer(); markerKey = inputs.key; requestedMarkers.clear();
    }
    if (inputs.swiftPlaceholder) {
        built.underlay = placeholderUnderlay(built, inputs, width);
        built.lineShifts.clear();
        return true;
    }
    for (const auto& marker : built.markerImages)
        markers.insert(markers.end(),{double(marker.decoration),peach::pointerLane(marker.source.data()),
                double(marker.source.size()),double(requestedMarkers.insert(marker.source).second)});
    auto bitmapRun = built.bitmapEmojiRuns.begin();
    const bool baseSystem = !built.emoji.empty() && fontRegistry().system(style.fontFamily.value_or(""), !apple);
    for (const auto& range : built.emoji) {
        while (bitmapRun != built.bitmapEmojiRuns.end() && bitmapRun->range.end <= range.start) ++bitmapRun;
        const bool hasRun = bitmapRun != built.bitmapEmojiRuns.end() && bitmapRun->range.start <= range.start;
        const double size = hasRun ? bitmapRun->fontSize : inputs.fontSize;
        const bool system = hasRun ? bitmapRun->systemFont : baseSystem;
        emojis.insert(emojis.end(),{double(range.start),double(range.end),size,double(system),
                peach::pointerLane(built.text.data() + range.start),double(range.end - range.start)});
    }
    int placeholderIndex = 0;
    for (const auto& symbol : built.symbols) {
        while (std::any_of(built.embeds.begin(),built.embeds.end(),[&](const auto& embed) { return embed.placeholder == placeholderIndex; })) ++placeholderIndex;
        const size_t at = symbols.size();
        symbols.resize(at + 7);
        symbols[at] = placeholderIndex++;
        symbols[at+1] = symbol.codePoint;
        symbols[at+2] = symbol.fontSize;
        color(symbols.data()+at+3,symbol.slot < 0 ? style.color : peach_text::typography(slot,symbol.slot).color);
    }
    bool code = false;
    // the runs of nested text carry their own decorations, and a mixed
    // paragraph's root runs theirs; a text with none decorates as a whole
    std::vector<const ParagraphRun*> decorated;
    for (const auto& run : built.runs)
        if (run.owner != slot || inputs.lineHeight.mixedParagraphs) decorated.push_back(&run);
    const auto addRun = [&](uint32_t start, uint32_t end, int runSlot, const Typography& typography) {
        namespace d = peach_text_decoration;
        const bool stroke = strokesDecoration(typography);
        const int kind = stroke ? typography.decorationStyle == 1 ? d::kDouble : d::kDashed :
                drawsSwiftUIDecoration(style,typography) ? d::kSwiftUISolid :
                drawsTextKitUnderline(style,typography) ? d::kTextKitUnderline : d::kNone;
        const bool background = !decorated.empty() && typography.textKitCodeBackground &&
                typography.backgroundColor && typography.backgroundColor->a > 0;
        if (!kind && !background) return;
        const size_t at = runs.size();
        runs.resize(at + d::kRunLanes);
        double* out = runs.data()+at;
        out[d::kStart] = start; out[d::kEnd] = end; out[d::kKind] = kind;
        out[d::kLine] = typography.decorationLine < 0 ? 0 : typography.decorationLine;
        color(out+d::kColor,typography.decorationColor.value_or(typography.color));
        out[d::kFontSize] = scaledFontSize(typography.hasFontSize ? typography.fontSize : inputs.fontSize,inputs.fontScale,typography);
        out[d::kCode] = background;
        if (background) {
            code = true;
            color(out+d::kBackground,*typography.backgroundColor);
            int colorSlot = runSlot;
            while (colorSlot != slot && !policyStyle(colorSlot,"borderColor").defined()) colorSlot = policyParent(colorSlot);
            const auto* border = peach_style_store::authoredBorderColor(colorSlot, policyContext.dark);
            out[d::kBorder] = border[3] > 0;
            std::copy_n(border, 4, out + d::kBorderColor);
        }
    };
    if (decorated.empty()) addRun(0,built.text.size(),slot,style);
    else for (const auto* run : decorated) addRun(run->start,run->end,run->slot,peach_text::typography(slot,run->slot));
    decoration = {0,double(pointer()),double(bool(built.attributed)),dpr,inputs.overlaySnapBias,
            inputs.pad.top + inputs.offsetY + inputs.overlaySnapBias,dpr,
            code ? naturalLineHeight(style,inputs.fontSize).value_or(inputs.fontSize * 1.2) : 0,
            peach::pointerLane(runs.data()),double(runs.size()/peach_text_decoration::kRunLanes)};
    return true;
}
bool Plan::resolveAssets(int slot, double dpr, Assets& out) const {
    for (size_t at = 0; at < markers.size(); at += 4) {
        const std::string source(peach::lanePointer<char>(markers[at + 1]), size_t(markers[at + 2]));
        auto& cache = peach_image::image_cache();
        const int entry = cache.cached_entry(source);
        if (entry) {
            cache.picture_use(source);
            built.attributed->decorations()[size_t(markers[at])].image =
                sk_ref_sp(static_cast<SkImage*>(cache.entry_image(entry)));
        }
#ifdef PEACH_GUEST
        else if (markers[at + 3] && !source.empty()) {
            requestGuestMarkerImage(source);
        }
#endif
    }
    for (size_t at = 0; at < emojis.size(); at += 6) {
        double raster[8]{};
#ifdef PEACH_GUEST
        const std::u16string_view text(peach::lanePointer<char16_t>(emojis[at + 4]), size_t(emojis[at + 5]));
        auto image = resolveGuestEmoji(text, emojis[at + 2], dpr, emojis[at + 3] != 0, false, raster);
#else
        sk_sp<SkImage> image;
        if (!resolveBrowserEmoji(slot, emojis.data() + at, dpr, raster, image)) return false;
#endif
        if (!image) continue;
        out.images.push_back(std::move(image));
        out.emojis.insert(out.emojis.end(), {emojis[at], emojis[at + 1]});
        out.emojis.insert(out.emojis.end(), std::begin(raster), std::end(raster));
    }
#ifndef PEACH_GUEST
    bool missingSymbols = false;
#endif
    for (size_t at = 0; at < symbols.size(); at += 7) {
        const auto point = uint32_t(symbols[at + 1]);
        auto vector = textSymbolVector(point);
        if (!vector) {
#ifdef PEACH_GUEST
            requestGuestTextSymbol(point, slot);
#else
            missingSymbols = true;
#endif
            continue;
        }
        for (const auto& layer : vector->layers) {
            out.symbolLayers.insert(out.symbolLayers.end(),
                    {symbols[at], symbols[at + 2], vector->y, vector->height});
            if (layer.color)
                out.symbolLayers.insert(out.symbolLayers.end(), layer.color->begin(), layer.color->end());
            else
                out.symbolLayers.insert(out.symbolLayers.end(), symbols.begin() + at + 3,
                        symbols.begin() + at + 7);
            out.symbolLayers.insert(out.symbolLayers.end(),
                    {peach::pointerLane(layer.path.data()), double(layer.path.size())});
        }
        out.symbolVectors.push_back(std::move(vector));
    }
#ifndef PEACH_GUEST
    if (missingSymbols) {
        const LazyFontScope scope(peach_core_scene::sceneSlots().handle(slot));
        requestTextResources(inputs.text);
    }
#endif
    out.symbols = {peach::pointerLane(out.symbolLayers.data()), double(out.symbolLayers.size() / 10)};
    return true;
}
}

namespace peach_text_prepare {
SkMatrix Plan::overlayMatrix(const SkMatrix& source, const double* g, double x, double y, bool snapshot) const {
    namespace t = peach_text_paint;
    if (snapshot) return SkMatrix::Translate(inputs.offsetX, inputs.offsetY + inputs.overlaySnapBias);
    SkMatrix matrix = source;
    matrix.preTranslate(x + g[t::kPadLeft] + g[t::kClipOffset] + g[t::kShiftX] + inputs.offsetX,
            y + g[t::kPadTop] + g[t::kShiftY] + inputs.offsetY + inputs.overlaySnapBias);
    return matrix;
}
void Plan::prepareNumeric(int slot,double fontGeneration,double now) {
    const auto& request = peach_paint::policyStyle(slot,"_numericText");
    numeric.enabled = request.truthy();
    numeric.text = inputs.text;
    std::string key = inputs.key;
    key.append(reinterpret_cast<const char*>(&width),sizeof(double));
    key.append(reinterpret_cast<const char*>(&height),sizeof(double));
    key.append(reinterpret_cast<const char*>(&fontGeneration),sizeof(double));
    numeric.key.assign(key.begin(),key.end());
    const auto& animated = request.get("animated");
    const auto& speed = request.get("speed");
    const auto& delay = request.get("delay");
    const auto& down = request.get("countsDown");
    const auto& value = request.get("value");
    double config[] = {double(numeric.enabled),peach::pointerLane(numeric.text.data()),double(numeric.text.size()),
            peach::pointerLane(numeric.key.data()),double(numeric.key.size()),inputs.fontSize,
            animated.truthy() && speed.numericValue() > 0 ? speed.numericValue() : 0,
            delay.defined() ? delay.numericValue() : 0,
            (down.defined() ? down.truthy() : value.numericValue() < 0) ? -1.0 : 1.0,now};
    numeric.set(config);

}
void Plan::receipt(uint64_t node,const double* placed,int flags,double x,double y,double dpr,double fontGeneration,bool clips) const {
    const auto text = peach::utf8(std::u16string_view(inputs.text).substr(0,16));
    const auto family = inputs.style.fontFamily.value_or("");
    const int pass = flags & 1 ? 0 : flags & 2 ? 1 : flags & 8 ? 2 : flags & 4 ? 3 : 4;
    double data[30] = {double(pointer()),double(bool(built.attributed)),double(pass),x+inputs.pad.left,y+inputs.pad.top,
            width,height,double(clips),dpr,fontGeneration,inputs.fontSize,double(inputs.clipToHostBounds),
            inputs.pad.left,inputs.pad.top,inputs.pad.right,inputs.pad.bottom,inputs.offsetX,inputs.offsetY,
            peach::pointerLane(text.data()),double(text.size()),peach::pointerLane(family.data()),
            inputs.style.fontFamily ? double(family.size()) : -1};
    std::copy_n(placed,8,data+22);
    peach_text_receipt::operation(node,2,data);
}
}
