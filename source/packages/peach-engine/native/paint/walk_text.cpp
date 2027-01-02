#include "walk_internal.h"
#include "../text/selection_geometry.h"

using namespace peach_walk;
using namespace peach_scene;

namespace peach_walk {

void paintParagraph(SkCanvas* canvas, const TextRecord& record, float x, float y, float scale) {
    const auto& shifts = record.lineShifts;
    if (!shifts.empty()) {
        auto& paragraph = static_cast<skia::textlayout::ParagraphImpl&>(*record.paragraph);
        const auto& style = paragraph.paragraphStyle();
        skia::textlayout::CanvasParagraphPainter painter(canvas, style.coreTextGlyphs(), scale,
                style.localBaselineScale(), style.coreTextHorizontalPhases());
        const auto lines = paragraph.lines();
        for (size_t index = 0; index < lines.size(); ++index)
            lines[index].paint(&painter, x + (index < shifts.size() ? shifts[index] : 0.0f), y);
        return;
    }
    record.paragraph->paint(canvas, x, y, scale);
}

// a single swiftui line clips at its fitted width. descenders can still
// extend below an exact line height, up to the enclosing view's clip.
static bool clipsLineWidthOnly(const TextRecord& record) {
    namespace text = peach_text_paint;
    constexpr int line = text::kSwiftUI | text::kClipLine;
    return (static_cast<int>(record.geometry[text::kFlags]) & line) == line;
}

// drawText's draw of the paragraph at the box origin: the same double sums
// as drawTextPaint, narrowed where CanvasKit narrows them

void drawText(SkCanvas* canvas, const TextRecord& record, double x, double y,
              double pendingDeviceScale, int slot, double walkDpr, int flags) {
    if (!record.paragraph && !record.attributed) return;
    namespace text = peach_text_paint;
    auto* rich = record.attributed;
    const double boxX = x, boxY = y;
    const double* g = record.geometry;
    const double contentX = boxX + g[text::kPadLeft] + g[text::kClipOffset] + g[text::kShiftX];
    const double contentY = boxY + g[text::kPadTop];
    const int geometryFlags = g[text::kFlags];
    const int owner = peach_text_input::textFieldOwner(slot);
    const bool input = (geometryFlags & text::kInput) && owner >= 0;
    const bool inputPadding = input && (geometryFlags & text::kInputPadding);
    const bool inlineField = input && owner == slot;
    double inlineScrollY = inlineField && std::isfinite(doubles(slot)[kScrollY]) ? doubles(slot)[kScrollY] : 0.0;
    if (inlineField && inlineScrollY != 0.0) {
        const double textHeight = rich ? rich->height() : record.paragraph->getHeight();
        inlineScrollY = std::clamp(inlineScrollY, 0.0, std::max(0.0, textHeight - g[text::kHeight]));
    }
    const double selectionY = contentY + (inlineField ? g[text::kOffsetY] - inlineScrollY : 0);
    using peach_text_input::PaintStage;
    const auto selection = [&](PaintStage stage, uint32_t options = 0) {
        // the empty caret aligns in the field, independently of the placeholder glyphs
        const bool placeholder = stage == PaintStage::caret && input && g[text::kClipOffset] != 0 &&
                (peach_paint::nodeFacts(slot).flags & peach_paint::kNodePlaceholder);
        const double selectionX = placeholder ? contentX - g[text::kClipOffset] : contentX;
        peach_text_input::paintTextInput(stage, slot, canvas, selectionX, selectionY, walkDpr, options);
    };
    const auto button = input && peach_text_input::clearButton
        ? peach_text_input::clearButton(owner) : peach_text_input::ClearButton{};
    double fieldX = boxX, fieldY = boxY;
    if (button.paint && !inlineField) {
        fieldX = boxX - doubles(slot)[kX] + doubles(owner)[kScrollX];
        fieldY = boxY - doubles(slot)[kY] + doubles(owner)[kScrollY];
    }
    const bool clips = record.clip || inputPadding || button.paint || inlineScrollY > 0;
    if (!rich) {
        if (inlineField && clips) {
            canvas->save();
            canvas->clipRect(SkRect::MakeLTRB(boxX, contentY - 1, boxX + record.boxWidth, contentY + g[text::kHeight] + 2),
                             SkClipOp::kIntersect, false);
            selection(PaintStage::highlight);
            canvas->restore();
        } else {
            selection(PaintStage::highlight);
        }
    }
    x += record.padLeft;
    y += record.padTop;
    if (clips) {
        double left = x, top = y, width = record.maxWidth, height = record.contentHeight;
        if (input) {
            const bool host = geometryFlags & text::kHostClip;
            left = boxX + g[text::kPadLeft] + (inlineField ? 0.0 : doubles(owner)[kScrollX]) - (host ? g[text::kPadLeft] : 0);
            top = contentY + (inlineField ? 0.0 : doubles(owner)[kScrollY]);
            height = g[text::kFittedHeight];
            if (inputPadding) {
                top += record.inputPadTop - (owner == slot ? 0 : doubles(slot)[kY]);
                double ownerWidth, ownerHeight;
                leafSize(owner, ownerWidth, ownerHeight);
                height = ownerHeight - record.inputPadTop - record.inputPadBottom;
            }
            if (host) {
                top -= g[text::kPadTop];
                height += g[text::kPadTop] + (g[text::kFittedHeight] < g[text::kHeight] ? 0 : record.padBottom);
            }
        } else if (clipsLineWidthOnly(record)) {
            const auto bounds = canvas->getLocalClipBounds();
            top = bounds.top();
            height = bounds.height();
        }
        canvas->save();
        if (button.paint) width = std::min(width, fieldX + button.left - left);
        canvas->clipRect(SkRect::MakeLTRB(left, top, left + width, top + height), SkClipOp::kIntersect, false);
    }
    const double originX = x + record.clipOffset + record.offsetX;
    const double originY = y + record.offsetY - inlineScrollY;
    if (geometryFlags & text::kSwiftPlaceholder) {
        if (record.underlay) {
            SkAutoCanvasRestore restore(canvas, true);
            canvas->translate(originX, originY);
            canvas->drawPicture(record.underlay);
        }
        if (clips) canvas->restore();
        return;
    }
    if (peach_replay::accepts(canvas, slot)) {
        const SkRect ink = (static_cast<int>(peach_replay::rows.size()) >= peach_replay::rowLimit
                ? SkRect::MakeEmpty() : record.inked ? record.ink : measureTextInk(record))
                .makeOffset(static_cast<float>(boxX), static_cast<float>(boxY));
        peach_replay::observe(canvas, slot, record.backing ? "text-backing" : "direct-text",
                              record.backing ? record.backing->image->uniqueID() : 0, ink,
                              record.dpr, walkDpr);
    }
    const auto ink = peach_text::fadeInk(slot);
    if (!ink.empty()) canvas->saveLayer(nullptr, nullptr);
    if (rich) rich->drawDecorations(canvas, originX, originY, pendingDeviceScale);
    if (rich) selection(PaintStage::highlight);
    if (record.underlay) {
        canvas->save();
        canvas->translate(originX, originY);
        canvas->drawPicture(record.underlay);
        canvas->restore();
    }
#ifndef PEACH_CORE_ABI
    peach::one::paintTextSelection(slot, canvas, originX, originY, record.paragraph, rich);
#endif
#if defined(PEACH_STAGE_CORE)
    constexpr bool numeric = false;
#else
    const bool numeric = !(flags & 3) && record.numeric.draw(
            peach_scene_node_handle(slot), canvas, record.geometryParagraph, record.geometryAttributed,
            record.overlay, contentX, contentY,
            record.numericOffsetX, record.numericOffsetY, g[text::kHeight], record.dpr);
#endif
    if (!numeric) {
        const bool useBacking = record.backing && inlineScrollY == 0.0;
        if (useBacking) {
            // sample in backing coordinates so a fractional translation keeps the same phase across the line.
            const auto& image = record.backing->image;
            const double dpr = std::isfinite(record.dpr) && record.dpr > 0 ? record.dpr : 1.0;
            const auto rect = SkRect::MakeXYWH(x, y, image->width() / dpr, image->height() / dpr);
            const auto local = SkMatrix::RectToRectOrIdentity(SkRect::Make(image->dimensions()), rect);
            SkPaint paint;
            // keep decal. clamping here to share the image pipeline flashed the tab bar for one frame.
            paint.setShader(image->makeShader(SkTileMode::kDecal, SkTileMode::kDecal,
                                             SkSamplingOptions(SkFilterMode::kLinear), &local));
            canvas->drawRect(rect, paint);
        } else {
            const bool local = std::isfinite(record.localBaselineY);
            SkAutoCanvasRestore restore(canvas, local);
            const double baselineY = local ? record.localBaselineY : originY;
            if (local) canvas->translate(0, static_cast<float>(originY - baselineY));
            if (rich) rich->draw(canvas, originX, baselineY, pendingDeviceScale);
            else paintParagraph(canvas, record, originX, baselineY, static_cast<float>(pendingDeviceScale));
        }
        if (record.overlay && !useBacking) {
            canvas->save();
            canvas->translate(originX, originY);
            canvas->drawPicture(record.overlay);
            canvas->restore();
        }
    }
    if (!ink.empty()) {
        peach_text::paintTextFade(canvas, originX, originY, record.paragraph, rich, ink);
        canvas->restore();
    }
    selection(PaintStage::readonlyHighlight);
    if (clips) canvas->restore();
    if (button.paint) button.paint(canvas, fieldX + button.centerX, fieldY + button.centerY, button.font);
    selection(PaintStage::handles,
              inlineField && paintFieldSelection(slot) != slot ? 0 : peach_text_input::textHandlesOnly);
    if (!(flags & 7)) {
        if (inlineField && clips) {
            canvas->save();
            canvas->clipRect(SkRect::MakeLTRB(boxX, contentY - 1, boxX + record.boxWidth, contentY + g[text::kHeight] + 2),
                             SkClipOp::kIntersect, false);
            selection(PaintStage::caret);
            canvas->restore();
        } else {
            selection(PaintStage::caret);
        }
    }
}

// an ios field paints its text's selection handles over its children, outside its clip
void drawFieldHandles(SkCanvas* canvas, int slot, double x, double y, double dpr) {
    const TextRecord* rec = textRecord(slot);
    if (!rec || !rec->live) return;
    namespace text = peach_text_paint;
    const double* d = doubles(slot);
    const double* g = rec->geometry;
    double scrollY = peach_text_input::isField(slot) && std::isfinite(d[kScrollY]) ? d[kScrollY] : 0.0;
    if (scrollY != 0.0 && (rec->attributed || rec->paragraph)) {
        const double textHeight = rec->attributed ? rec->attributed->height() : rec->paragraph->getHeight();
        scrollY = std::clamp(scrollY, 0.0, std::max(0.0, textHeight - g[text::kHeight]));
    }
    peach_text_input::paintTextInput(
            peach_text_input::PaintStage::handles, slot, canvas,
            x + d[kX] + g[text::kPadLeft] + g[text::kClipOffset] + g[text::kShiftX],
            y + d[kY] + g[text::kPadTop] + (peach_text_input::isField(slot) ? g[text::kOffsetY] - scrollY : 0), dpr);
}

// the node's own matrix under the canvas's, at its painted origin

SkRect measureTextInk(const TextRecord& record, bool drawn) {
    if (!record.paragraph && !record.attributed) return SkRect::MakeEmpty();
    SkRect ink = record.attributed ? record.attributed->inkBounds() : SkRect::MakeEmpty();
    if (record.paragraph) {
    std::vector<skia::textlayout::LineMetrics> lines;
    if (!drawn) record.paragraph->getLineMetrics(lines);
    for (const skia::textlayout::LineMetrics& line : lines) {
        const float left = static_cast<float>(line.fLeft);
        const float right = static_cast<float>(line.fLeft + line.fWidth);
        const float baseline = static_cast<float>(line.fBaseline);
        ink.join(SkRect::MakeLTRB(left, baseline - static_cast<float>(line.fAscent), right,
                                  baseline + static_cast<float>(line.fDescent)));
        for (const auto& [start, style] : line.fLineMetrics) {
            const SkFontMetrics& font = style.font_metrics;
            const float underline = font.fUnderlinePosition + font.fUnderlineThickness * 3;
            ink.join(SkRect::MakeLTRB(left, baseline + font.fTop, right,
                                      baseline + std::max(font.fBottom, underline)));
        }
    }
    // visit walks the glyph runs the paragraph paints, at the positions it
    // draws them. extendedVisit indexes an empty style slice (a line's "\n")
    // one past its run, which release skia's bounds check traps
    std::vector<SkRect> bounds;
    record.paragraph->visit([&](int, const skia::textlayout::Paragraph::VisitorInfo* info) {
        if (!info) return;
        bounds.resize(static_cast<size_t>(info->count));
        info->font.getBounds({info->glyphs, bounds.size()}, bounds, nullptr);
        for (int i = 0; i < info->count; i++) {
            ink.join(bounds[i].makeOffset(info->origin + info->positions[i]));
        }
    });
    }
    if (!record.lineShifts.empty()) {
        const auto [left, right] = std::minmax_element(record.lineShifts.begin(), record.lineShifts.end());
        ink.fLeft += std::min(0.0f, *left);
        ink.fRight += *right;
    }
    if (record.overlay) ink.join(record.overlay->cullRect());
    if (record.underlay) ink.join(record.underlay->cullRect());
    ink.offset(static_cast<float>(record.padLeft + record.clipOffset + record.offsetX),
               static_cast<float>(record.padTop + record.offsetY));
    if (record.clip) {
        auto bounds = SkRect::MakeXYWH(record.padLeft, record.padTop, record.maxWidth, record.contentHeight);
        if (clipsLineWidthOnly(record)) {
            bounds.fTop = ink.top();
            bounds.fBottom = ink.bottom();
        }
        if (!ink.intersect(bounds)) ink.setEmpty();
    }
    return ink;
}

const SkRect& textInk(TextRecord& record) {
    if (!record.inked) {
        record.ink = measureTextInk(record);
        record.inked = true;
    }
    return record.ink;
}

const SkRect& textLetters(TextRecord& record) {
    if (!record.lettered) {
        record.letters = measureTextInk(record, true);
        record.lettered = true;
    }
    return record.letters;
}


bool translatedPresentationLayer(int flags, const double* values) {
    return (flags & kPresentationLayerTransform) && (flags & kTransform) &&
            values[kMatrix + 2] != 0;
}

int textLayoutOrigin(int slot, double& x, double& y, bool& transformed) {
    x = y = 0;
    transformed = false;
    bool backingPath = true;
    int root = slot;
    int steps = 0;
    for (int at = slot; at >= 0 && steps < 512; at = ints(at)[kParent], ++steps) {
        const double* d = doubles(at);
        // a promoted backing layer already composites its subtree with bilinear filtering.
        if (backingPath && (peach_paint::nodeFacts(at).flags & peach_paint::kNodePromoted)) {
            backingPath = false;
        }
        x += d[kX];
        y += d[kY];
        if (backingPath) {
            const double* m = d + kMatrix;
            transformed |= d[kZoomScale] != 0 || translatedPresentationLayer(ints(at)[kFlags], d) ||
                    ((ints(at)[kFlags] & kTransform) &&
                     (m[0] != 1 || m[1] != 0 || m[3] != 0 || m[4] != 1));
            if (ints(at)[kFlags] & kPortalView) backingPath = false;
        }
        root = at;
    }
    return root;
}

bool textCurrent(int slot, double dpr, double fontGeneration, int flags) {
    TextRecord* rec = textRecord(slot);
    if (flags & kWalkJsText || !rec ||
            peach_text_input::holdsCaret(slot)) return false;
    TextRecord& record = *rec;
    if (!record.live || !leafSizeCurrent(slot, record) || record.dpr != dpr ||
            record.fontGeneration != fontGeneration) return false;
#ifndef PEACH_STANDALONE_CORE
    if (peach_core_scene::sceneReplaysText(slot) &&
            record.imported.layoutFontGeneration != peach_text::fontLayoutGeneration())
        return false;
#endif
    if (record.originRoot >= 0) {
        const uint64_t promotedGen = peach_paint::promotedLayerGeneration;
        if (record.originPromotedGen != promotedGen ||
                record.originBounds != doubles(record.originRoot)[kBoundsGen]) {
            double x, y;
            bool transformed;
            const int root = textLayoutOrigin(slot, x, y, transformed);
            // a scale or rotation crossing identity changes the paragraph's backing
            // policy even when its layout origin stays fixed. varying a nonidentity
            // transform keeps the same record throughout the animation.
            if (x != record.originX || y != record.originY ||
                    transformed != record.originTransformed) return false;
            record.originRoot = root;
            record.originBounds = doubles(root)[kBoundsGen];
            record.originPromotedGen = promotedGen;
        }
    }
    return true;
}

bool textCurrent(const Walk& walk, int slot) {
    return textCurrent(slot, walk.dpr, walk.fontGeneration, walk.flags);
}

// drops a picture's oldest rasters until `keep` remain
void eraseEmbeddedRasters(uint32_t pictureId, size_t keep) {
    size_t count = 0;
    for (const EmbeddedRaster& raster : embeddedRasters) count += raster.pictureId == pictureId;
    for (auto it = embeddedRasters.begin(); it != embeddedRasters.end() && count > keep;) {
        if (it->pictureId != pictureId) {
            ++it;
            continue;
        }
        it = embeddedRasters.erase(it);
        --count;
    }
}

void eraseEmbedded(int host) {
    const auto found = embeddedPictures.find(host);
    if (found == embeddedPictures.end()) return;
    const uint32_t id = found->second.picture->uniqueID();
    embeddedPictures.erase(found);
    const auto readers = embeddedReaders.find(id);
    if (readers == embeddedReaders.end() || --readers->second > 0) return;
    embeddedReaders.erase(readers);
    eraseEmbeddedRasters(id, 0);
}

extern "C" EMSCRIPTEN_KEEPALIVE void peach_paint_embed_picture(int host, SkPicture* picture,
                                                               double width, double height) {
    eraseEmbedded(host);
    if (!picture) return;
    embeddedPictures[host] = {ints(host)[kTag], sk_ref_sp(picture), width, height};
    embeddedReaders[picture->uniqueID()]++;
}

// the inline attachments a text paints itself: those reached through its
// nested texts. one reached through a view branch belongs to that view
void textBranchEmbeds(int slot, std::vector<int>& embeds) {
    peach_core_scene::sceneInlineEmbeds(slot, embeds);
    std::erase_if(embeds, [slot](int embed) {
        int branch = embed;
        for (int steps = 0; steps < 512 && ints(branch)[kParent] >= 0 && ints(branch)[kParent] != slot;
             ++steps)
            branch = ints(branch)[kParent];
        return ints(branch)[kParent] != slot || !(ints(branch)[kFlags] & kTextNode);
    });
}

// the raster of a picture covering `device` pixels, or null where the picture
// draws as vectors: a placement wider than its reader count allows, or a canvas
// that draws into no gpu target, such as a recording
sk_sp<SkImage> embeddedRaster(SkCanvas* canvas, const EmbeddedPicture& embedded,
                              const SkRect& device) {
#if defined(SK_GRAPHITE)
    const void* context = canvas->recorder();
#else
    const void* context = nullptr;
#endif
    if (!context) return nullptr;
    const uint32_t id = embedded.picture->uniqueID();
    const auto readers = embeddedReaders.find(id);
    if (readers == embeddedReaders.end()) return nullptr;
    const double scale = jsMax(device.width() / embedded.width, device.height() / embedded.height);
    if (!(scale > 0)) return nullptr;
    const int step = static_cast<int>(std::ceil(2 * std::log2(scale)));
    const double rasterScale = std::exp2(step / 2.0);
    const int width = static_cast<int>(std::ceil(embedded.width * rasterScale));
    const int height = static_cast<int>(std::ceil(embedded.height * rasterScale));
    if (width > (readers->second > kEmbeddedRasterReaders ? kEmbeddedRasterMaxWidth
                                                          : kEmbeddedRasterSmallWidth))
        return nullptr;
    for (const EmbeddedRaster& raster : embeddedRasters)
        if (raster.pictureId == id && raster.context == context && raster.step == step)
            return raster.image;
    sk_sp<SkSurface> surface =
            canvas->makeSurface(canvas->imageInfo().makeWH(std::max(1, width), std::max(1, height)));
    if (!surface) return nullptr;
    SkCanvas* target = surface->getCanvas();
    target->clear(SkColors::kTransparent);
    target->scale(static_cast<float>(width / embedded.width),
                  static_cast<float>(height / embedded.height));
    target->drawPicture(embedded.picture.get());
    sk_sp<SkImage> image = surface->makeImageSnapshot();
    if (!image) return nullptr;
    eraseEmbeddedRasters(id, kEmbeddedRastersPerPicture - 1);
    embeddedRasters.push_back({id, context, step, image});
    return image;
}

// an image node registered for a canvas item draws the item's picture in the
// node's box, clipped to it
bool paintEmbedded(Walk& walk, int slot, double x, double y, double w, double h) {
    const auto found = embeddedPictures.find(slot);
    if (found == embeddedPictures.end()) return false;
    if (ints(slot)[kTag] != found->second.hostTag) {
        eraseEmbedded(slot);
        return false;
    }
    // the picture changes without the map's tree changing
    walk.unrecorded++;
    const EmbeddedPicture& embedded = found->second;
    if (!(w > 0 && h > 0 && embedded.width > 0 && embedded.height > 0)) return true;
    SkCanvas* canvas = walk.canvas;
    const SkRect box = SkRect::MakeXYWH(static_cast<float>(x), static_cast<float>(y),
                                        static_cast<float>(w), static_cast<float>(h));
    const SkMatrix matrix = canvas->getTotalMatrix();
    const bool wireframe = drawsWireframe();
    if (!wireframe && matrix.rectStaysRect()) {
        if (sk_sp<SkImage> image = embeddedRaster(canvas, embedded, matrix.mapRect(box))) {
            canvas->drawImageRect(image, box, SkSamplingOptions(SkFilterMode::kLinear), nullptr);
            walk.drawn++;
            return true;
        }
    }
    canvas->save();
    canvas->clipRect(box, true);
    canvas->translate(static_cast<float>(x), static_cast<float>(y));
    canvas->scale(static_cast<float>(w / embedded.width), static_cast<float>(h / embedded.height));
    if (wireframe) {
        peach_image_paint::drawPictureContours(canvas, peach_wireframe::state().surface,
                                              *embedded.picture, recordingScale(walk), walk.dpr);
    } else {
        canvas->drawPicture(embedded.picture.get());
    }
    canvas->restore();
    walk.drawn++;
    return true;
}

}  // namespace peach_walk

extern "C" EMSCRIPTEN_KEEPALIVE double* peach_paragraph_ink(double handle) {
    auto* paragraph = peach::lanePointer<skia::textlayout::Paragraph>(handle);
    if (!paragraph) return nullptr;
    SkRect ink = SkRect::MakeEmpty();
    bool unsupported = false;
    paragraph->visit([&](int, const skia::textlayout::Paragraph::VisitorInfo* run) {
        if (!run) return;
        struct Outline {
            SkRect& ink;
            const skia::textlayout::Paragraph::VisitorInfo& run;
            bool& unsupported;
            int index = 0;
        } outline{ink, *run, unsupported};
        run->font.getPaths({run->glyphs, static_cast<size_t>(run->count)},
                [](const SkPath* path, const SkMatrix& matrix, void* context) {
                    auto& outline = *static_cast<Outline*>(context);
                    const SkPoint offset = outline.run.origin +
                            outline.run.positions[outline.index++];
                    if (path) {
                        outline.ink.join(matrix.mapRect(path->computeTightBounds())
                                .makeOffset(offset));
                    } else if (!(outline.run.flags &
                            skia::textlayout::Paragraph::kWhiteSpace_VisitorFlag)) {
                        outline.unsupported = true;
                    }
                }, &outline);
    });
    if (unsupported) return nullptr;
    static double result[4];
    result[0] = ink.x();
    result[1] = ink.y();
    result[2] = ink.width();
    result[3] = ink.height();
    return result;
}

bool textLeafTransformedBacking(int slot, bool swift) {
    if (paintPersonality != 1) return false;
    int steps = 0;
    for (int at = slot; at >= 0 && steps < 512; at = ints(at)[kParent], ++steps) {
        if (peach_paint::nodeFacts(at).flags & peach_paint::kNodePromoted) break;
        const double* values = peach_core_scene::sceneRecordValues(at);
        if (swift && (translatedPresentationLayer(ints(at)[kFlags], doubles(at)) ||
                     (values[peach_core_scene::kZoomScaleSet] &&
                      values[peach_core_scene::kZoomScale] != 1))) return true;
        if (peach_style_store::transformSamplesTextBacking(at, swift)) return true;
        if (ints(at)[kFlags] & kPortalView) break;
    }
    return false;
}

// a text's draw at its paint, relative to its box origin; `paragraph` is the
// shaped paragraph javascript owns, which drops this record before it frees,
// relays out or replaces it, and 0 draws nothing
double textBackingBaseline(int slot, const double* geometry) {
    const int flags = geometry[peach_text_paint::kFlags];
    return (flags & peach_text_paint::kSwiftUI) &&
                   paintStyleValue(slot, "_lineAscent").kind != peach_paint::kNumber
            ? geometry[peach_text_paint::kOffsetY] : NAN;
}

extern "C" void peach_paint_text_underlay(int slot, SkPicture* picture, const float* shifts, size_t count) {
    auto& record = ensureTextRecord(slot);
    record.underlay = sk_ref_sp(picture);
    auto& previous = record.lineShifts;
    if (previous.size() == count && (!count || std::equal(previous.begin(), previous.end(), shifts)))
        return;
    if (count) previous.assign(shifts, shifts + count);
    else previous.clear();
    record.backing.reset();
}

// `overlay` is the SkPicture handle drawTextOverlays recorded at the paragraph
// origin, which the record keeps its own reference to, and 0 is none
extern "C" void peach_paint_text_record(
        int slot, double paragraph, double dpr, double fontGeneration, double padLeft,
        double padTop, double clipOffset, double offsetX, double offsetY, int clip,
        double maxWidth, double contentHeight, double overlay, double localBaselineY) {
    if (slot < 0) return;
    peach_paint::retainedChanged(slot);
    TextRecord& record = ensureTextRecord(slot);
    auto* attributed = record.geometryAttributed && record.geometryParagraph == static_cast<uintptr_t>(paragraph)
            ? peach::lanePointer<peach_text::AttributedParagraph>(paragraph) : nullptr;
    const bool retainBacking = record.backing && !attributed && (clip & 2) && !overlay && !record.overlay &&
            (attributed ? record.attributed == attributed : record.paragraph == peach::lanePointer<skia::textlayout::Paragraph>(paragraph)) &&
            record.dpr == dpr && record.fontGeneration == fontGeneration &&
            record.clipOffset == clipOffset && record.offsetX == offsetX &&
            record.offsetY == offsetY && record.maxWidth == maxWidth &&
            record.contentHeight == contentHeight;
    record.live = true;
    leafSize(slot, record.boxWidth, record.boxHeight);
    record.attributed = attributed;
    record.paragraph = attributed ? nullptr : peach::lanePointer<skia::textlayout::Paragraph>(paragraph);
    record.dpr = dpr;
    record.fontGeneration = fontGeneration;
    record.realizationGeneration = doubles(slot)[kSubGen];
    record.realizationFloor = peach_paint_floor();
    record.padLeft = padLeft;
    record.padTop = padTop;
    record.clipOffset = clipOffset;
    record.offsetX = offsetX;
    record.offsetY = offsetY;
    record.localBaselineY = localBaselineY;
    record.originRoot = (clip & 4) ? textLayoutOrigin(slot, record.originX, record.originY, record.originTransformed) : -1;
    record.originBounds = record.originRoot >= 0 ? doubles(record.originRoot)[kBoundsGen] : -1;
    record.originPromotedGen = record.originRoot >= 0 ? peach_paint::promotedLayerGeneration : 0;
    record.clip = (clip & 1) != 0;
    record.direct = (clip & 8) != 0 || record.numeric.enabled ||
            (peach_paint::nodeFacts(slot).flags & peach_paint::kNodeSelection)
#ifndef PEACH_CORE_ABI
            || peach::one::hasTextSelection(slot)
#endif
            ;
    record.maxWidth = maxWidth;
    record.contentHeight = contentHeight;
    record.overlay = sk_ref_sp(peach::lanePointer<SkPicture>(overlay));
    if (!retainBacking) record.backing.reset();
    if ((clip & 2) && (record.paragraph || record.attributed) && !retainBacking &&
        std::isfinite(dpr) && dpr > 0 && std::isfinite(maxWidth) && std::isfinite(contentHeight)) {
        const double rawW = std::ceil(maxWidth * dpr - 1.0 / 1024);
        const double rawH = std::ceil(contentHeight * dpr - 1.0 / 1024);
        if (rawW > 0 && rawH > 0 && rawW <= 16384 && rawH <= 16384) {
            const int width = static_cast<int>(rawW);
            const int height = static_cast<int>(rawH);
            const SkSurfaceProps iosProps(SkSurfaceProps::kIosTextMask_Flag, kUnknown_SkPixelGeometry, 0, 1);
            auto surface = SkSurfaces::Raster(SkImageInfo::MakeN32Premul(width, height),
                    paintPersonality == 1 ? &iosProps : nullptr);
            if (surface) {
                SkCanvas* local = surface->getCanvas();
                local->clear(SK_ColorTRANSPARENT);
                local->scale(static_cast<float>(dpr), static_cast<float>(dpr));
                const double localX = clipOffset + offsetX;
                const double localY = offsetY;
                if (record.attributed) {
                    record.attributed->draw(local, localX, localY, 1);
                } else paintParagraph(local, record, localX, localY, 1);
                if (record.overlay) {
                    local->translate(localX, localY);
                    local->drawPicture(record.overlay);
                }
                if (auto snapshot = surface->makeImageSnapshot())
                    record.backing = std::make_unique<TextBackingRaster>(
                            std::move(snapshot), width, height);
            }
        }
    }
    record.inked = record.lettered = false;
}

extern "C" int peach_scene_node_valid(uint64_t node);

extern "C" const double* peach_paint_selection_record(uint64_t node) {
    if (!peach_scene_node_valid(node)) return nullptr;
    const int slot = static_cast<uint32_t>(node);
    const TextRecord* rec = textRecord(slot);
    return rec && rec->selectionLive ? rec->selection : nullptr;
}

bool peach_text_input::prepareSelectionParagraph(uint64_t node) {
    if (!peach_scene_node_valid(node)) return false;
    const int slot = static_cast<uint32_t>(node);
    if (peach_core_scene::sceneReplaysText(slot)) return peach_paint_selection_record(node) != nullptr;
    if (!peach_text::fontCollection()) return false;
    if (!peach_text_data_ready()) {
        const auto text = peach_core_scene::collectedSceneText(slot);
        if (peach_text_require_utf8(text.data(), text.size())) return false;
    }

    auto inputs = peach_text::paragraphInputs(slot, peach_core_scene::sceneDevice().scale);
    const double width = std::max(0.0, inputs.width - inputs.pad.left - inputs.pad.right);
    const auto* built = peach_text::ensureParagraph(slot, width, inputs);
    if (!built || !peach_scene_node_valid(node)) return false;

    auto& record = ensureTextRecord(slot);
    const void* pointer = built->attributed ? static_cast<void*>(built->attributed.get())
                                            : static_cast<void*>(built->paragraph.get());
    const double paragraph[] = {double(reinterpret_cast<uintptr_t>(pointer)),
                                double(built->attributed != nullptr), static_cast<float>(width)};
    prepareSelection(slot, paragraph, record.selection);
    record.selectionLive = true;
    return true;
}

#ifndef PEACH_STANDALONE_CORE
namespace peach_walk {

// placement of a resolved geometry: data holds
// the paragraph, dpr, font generation, text offset x, right and bottom
// padding and overlay, and takes the eight placed values back
void placeText(int slot, TextRecord& record, double* data) {
    record.numericOffsetX = data[3];
    record.numericOffsetY = record.geometry[peach_text_paint::kOffsetY];
    record.padBottom = data[5];
    const double* g = record.geometry;
    const int flags = g[peach_text_paint::kFlags];
    const bool swift = flags & peach_text_paint::kSwiftUI;
    const bool input = flags & peach_text_paint::kInput;
    const bool uikit = peach_paint::policyLayoutFlag(slot, "_uikitLabel");
    bool transformedBacking = textLeafTransformedBacking(slot, swift);
    // ios text layers composite integer-pixel backing bitmaps with bilinear filtering at fractional origins
    const bool trackOrigin = paintPersonality == 1 && !input;
    if (!transformedBacking && trackOrigin && !swift && data[1] > 0) {
        double ox = 0, oy = 0;
        bool ignored = false;
        textLayoutOrigin(slot, ox, oy, ignored);
        const bool hostClip = g[peach_text_paint::kClips] != 0 && (flags & peach_text_paint::kHostClip);
        const double px = (ox + (hostClip ? 0 : g[peach_text_paint::kPadLeft])) * data[1];
        const double py = (oy + (hostClip ? 0 : g[peach_text_paint::kPadTop])) * data[1];
        if (std::abs(px - std::round(px)) > 1e-3 || std::abs(py - std::round(py)) > 1e-3)
            transformedBacking = true;
    }
    const auto [baseline, lastBaseline] = [&]() -> std::pair<double, double> {
        if (!uikit) return {};
        const auto ends = [](double first, const std::vector<skia::textlayout::LineMetrics>& lines) {
            return std::pair{first, lines.empty() ? first
                                                  : first + lines.back().fBaseline - lines.front().fBaseline};
        };
        if (record.geometryAttributed) {
            auto* ap = peach::lanePointer<peach_text::AttributedParagraph>(data[0]);
            return ap ? ends(ap->alphabeticBaseline(), ap->lines()) : std::pair{0.0, 0.0};
        }
        auto* p = peach::lanePointer<skia::textlayout::Paragraph>(data[0]);
        if (!p) return {};
        std::vector<skia::textlayout::LineMetrics> lines;
        if (p->lineNumber() > 1) p->getLineMetrics(lines);
        return ends(p->getAlphabeticBaseline(), lines);
    }();
    const peach_text_paint::LeafMetrics metrics{
        g[peach_text_paint::kWidth], g[peach_text_paint::kHeight], data[1], g[peach_text_paint::kPadLeft], g[peach_text_paint::kPadTop], data[4], data[5],
        data[3], g[peach_text_paint::kOffsetY], g[peach_text_paint::kShiftX], g[peach_text_paint::kShiftY], g[peach_text_paint::kClipOffset], g[peach_text_paint::kFittedHeight],
        baseline, lastBaseline,
        g[peach_text_paint::kClips] != 0, bool(flags & peach_text_paint::kHostClip),
        uikit,
        bool(flags & peach_text_paint::kBacking), swift, bool(flags & peach_text_paint::kCoreText), input,
        transformedBacking};
    const auto placed = peach_text_paint::leafPlacement(metrics);
    const int placedFlags = static_cast<int>(placed.flags) | (trackOrigin ? 4 : 0);
    peach_paint_text_record(
            slot, data[0], data[1], data[2], placed.padLeft, placed.padTop,
            placed.clipOffset, placed.offsetX, placed.offsetY, placedFlags,
            placed.width, placed.height, data[6], textBackingBaseline(slot, g));
    const double output[] = {placed.padLeft, placed.padTop, placed.clipOffset,
            placed.offsetX, placed.offsetY, double(placedFlags), placed.width, placed.height};
    std::copy_n(output, 8, data);
}

bool importedTextLeaf(double dpr, double fontGeneration, int slot) {
    namespace portable = peach_text_record;
    auto& record = ensureTextRecord(slot);
    const auto program = portable::read(slot);
    if (!program.length) {
        peach_paint_text_record(slot,0,dpr,fontGeneration,0,0,0,0,0,0,0,0,0,NAN);
        return true;
    }
    auto* fonts = walkFonts ? walkFonts : callerFonts;
    if (!fonts || !record.imported.prepare(program, sk_ref_sp(fonts), fontGeneration, slot)) return false;
    auto& imported = record.imported;
    if (imported.changed)
        peach_paint_text_underlay(slot, imported.underlay.get(), imported.lineShifts.data(), imported.lineShifts.size());
    const double* placement = imported.lanes.data();
    record.geometryParagraph = imported.pointer();
    record.geometryAttributed = bool(imported.attributed);
    record.geometryLive = true;
    std::copy_n(placement, 10, record.geometry);
    std::copy_n(placement + portable::kResolvedGeometry, 5, record.geometry + 10);
    record.geometry[4] = dpr;
    if (imported.changed) {
        static_assert(peach_text_input::kSelectionRecordSize == portable::kSelectionLanes + 2);
        const auto* selection = placement + portable::kSelection;
        std::copy_n(selection + 2, portable::kSelectionLanes - 2, record.selection + 2);
        peach_text::setSelectionSpan(record.selection, selection[1]);
        record.selectionLive = true;
        imported.placeEmbeds(slot);
    }
    record.selection[0] = peach::pointerLane(reinterpret_cast<void*>(imported.pointer()));
    record.selection[1] = record.geometryAttributed;
    record.numeric = imported.numeric;
    record.inputPadTop = placement[portable::kNumeric+6]; record.inputPadBottom = placement[portable::kNumeric+7];
    record.numericOffsetX = placement[10];
    record.numericOffsetY = record.geometry[peach_text_paint::kOffsetY];
    record.padBottom = placement[12];
    const double* placed = placement + portable::kPlaced;
    peach_paint_text_record(slot, record.selection[0], dpr, fontGeneration, placed[0], placed[1],
            placed[2], placed[3], placed[4], placed[5], placed[6], placed[7],
            peach::pointerLane(imported.overlay.get()), textBackingBaseline(slot, record.geometry));
    return true;
}

constexpr int kTextOffFrame = 1;
constexpr int kTextPrewarm = 2;
constexpr int kTextRecording = 4;
constexpr int kTextFlatBake = 8;
constexpr int kTextDrawNow = 16;

struct TextLeafPaint {
    SkCanvas* canvas;
    double x, y, width, dpr, font, now, stamp;
    int pass;
};

void drawPreparedText(TextRecord& record, int slot, const TextLeafPaint& args) {
    const int pass = args.pass;
    if (!(pass & kTextDrawNow)) return;
    const double scale = pass & kTextRecording ? args.dpr : 1;
    const int flags = (pass & (kTextOffFrame | kTextPrewarm | kTextRecording)) |
                      (pass & kTextFlatBake ? kTextRecording : 0);
    drawText(args.canvas, record, args.x, args.y, scale, slot, args.dpr, flags);
}

bool finishTextLeaf(uint64_t node, TextRecord& record, const TextLeafPaint& args) {
    const int slot = static_cast<uint32_t>(node);
    const auto& plan = *record.prepared;
    const double dpr = args.dpr;
    const int pass = args.pass;
    peach_text_prepare::Assets assets;
    if (!plan.resolveAssets(slot, dpr, assets)) return false;
    sk_sp<SkPicture> overlay;
    if (!assets.emojis.empty() || assets.symbols[1] || !plan.runs.empty()) {
        const bool wireframe = drawsWireframe();
        const auto ink = peach_wireframe::ink();
        const int flags = plan.overlayFlags | (wireframe ? 4 : 0);
        const bool snapshot = record.numeric.enabled && !(pass & (kTextOffFrame | kTextPrewarm));
        const double pendingScale = snapshot || (pass & kTextRecording)
                ? dpr : recordingPendingScale(args.canvas);
        double data[25] = {double(plan.pointer()), double(record.geometryAttributed), dpr,
            plan.inputs.overlaySnapBias, dpr, pendingScale, double(flags),
            ink.fR, ink.fG, ink.fB, ink.fA, peach::pointerLane(assets.emojis.data()),
            double(assets.emojis.size() / 10), assets.symbols[0], assets.symbols[1]};
        std::copy(plan.decoration.begin(), plan.decoration.end(), data + 15);
        const auto matrix = plan.overlayMatrix(args.canvas->getTotalMatrix(), record.geometry,
                args.x, args.y, snapshot);
        overlay = peach_text_overlay::record(data, &matrix);
    }
    const double data[8] = {double(plan.pointer()), dpr, args.font, plan.inputs.offsetX,
        plan.inputs.pad.right, plan.inputs.pad.bottom, peach::pointerLane(overlay.get())};
    peach_paint_text_underlay(slot, plan.built.underlay.get(), plan.built.lineShifts.data(), plan.built.lineShifts.size());
    double placed[8];
    std::copy_n(data, 8, placed);
    placeText(slot, record, placed);
    peach_text_transport::archive(slot, {record.geometryParagraph, record.geometryAttributed, record.geometry,
            record.selection, record.numeric, record.inputPadTop, record.inputPadBottom, data, placed,
            record.underlay, record.lineShifts});
    plan.receipt(node, placed, pass, args.x, args.y, dpr, args.font,
            record.geometry[peach_text_paint::kClips]);
    drawPreparedText(record, slot, args);
    return true;
}

bool prepareTextLeaf(uint64_t node, int slot, const TextLeafPaint& args) {
    const double dpr = args.dpr, font = args.font;
    auto& record = ensureTextRecord(slot);
    peach_paint::paintNodeFacts[slot].leafPaintStamp = args.stamp;
    if (peach_core_scene::sceneReplaysText(slot)) {
        if (!importedTextLeaf(dpr, font, slot)) return false;
        drawPreparedText(record, slot, args);
        return 1;
    }
    // the text shapes against the fonts the painting walk holds
    if (auto* fonts = walkFonts ? walkFonts : callerFonts)
        peach_text::setFontCollection(sk_ref_sp(fonts));
    if (!record.prepared) record.prepared = std::make_unique<peach_text_prepare::Plan>();
    auto& plan = *record.prepared;
    if (!plan.prepare(slot, dpr, args.width)) {
        double kept[21] = {0, 0, 0, peach_text::kParagraphPeek};
        double selection[3] = {};
        if (peach_text::paragraphBuildOperation(slot, 34, kept)) {
            selection[0] = kept[0];
            selection[1] = kept[14];
            selection[2] = kept[20];
        }
        peach_text_input::prepareSelection(slot, selection, record.selection);
        record.selectionLive = true;
        peach_text_record::clear(slot);
        peach_paint_text_record(slot, 0, dpr, font, 0, 0, 0, 0, 0, 0, 0, 0, 0, NAN);
        drawPreparedText(record, slot, args);
        return 1;
    }
    std::copy(plan.geometry.begin(), plan.geometry.end(), record.geometry);
    record.geometryParagraph = plan.pointer();
    record.geometryAttributed = bool(plan.built.attributed);
    record.geometryLive = true;
    const double selection[] = {double(plan.pointer()), double(record.geometryAttributed), plan.width};
    peach_text_input::prepareSelection(slot, selection, record.selection);
    record.selection[10] = plan.width;
    record.selectionLive = true;
    resolveTextGeometry(slot, record.geometryParagraph, record.geometryAttributed, record.geometry);
    plan.prepareNumeric(slot, font, args.now);
    record.numeric = plan.numeric;
    record.inputPadTop = record.selection[31];
    record.inputPadBottom = record.selection[32];
    std::vector<int32_t> embeds;
    for (const auto& embed : plan.built.embeds) embeds.push_back(embed.slot);
    peach_core_scene::setSceneInlineEmbeds(slot, embeds.data(), embeds.size());
    return finishTextLeaf(node, record, args);
}

bool prepareWalkTextLeaf(const Walk& walk, int slot, double x, double y, double width) {
#ifndef PEACH_GUEST
    if (!peach_text_data_ready()) {
        const auto* text = peach_selection_collect(slot);
        if (peach_text_require_utf16(text, peach_selection_text_length())) return false;
    }
#endif
    const auto& wireframe = peach_wireframe::state();
    const auto stamp = (int64_t(walk.paintEpoch) & ~3ll) +
        (kClientPaintWalk && wireframe.structural && wireframe.scope[0] > 0 ? 2 : 0) + peach_paint::policyContext.dark;
    const int pass = ((walk.flags & kWalkPrewarmContext) ? kTextPrewarm : 0) |
        ((walk.flags & kWalkRecording) ? kTextRecording : 0) |
        ((walk.flags & kWalkFlatBakeContext) || flattenCanvas ? kTextFlatBake : 0);
    const bool numeric = peach_paint::policyStyle(slot, "_numericText").truthy();
#ifdef PEACH_GUEST
    const double now = numeric ? peach_paint::policyContext.frameTime : 0;
#else
    const double now = numeric ? peach::hostNow() : 0;
#endif
    return prepareTextLeaf(peach_scene_node_handle(slot), slot,
        {walk.canvas, x, y, width, walk.dpr, walk.fontGeneration, now, double(stamp), pass});
}

}  // namespace peach_walk
namespace {

// the ink of the paragraph a text last read, since outline traversal is costly
struct ShaderInk {
    uintptr_t pointer = 0;
    std::string key;
    double width = NAN;
    bool outline = false;
    double rect[4] = {};
};
std::unordered_map<int, ShaderInk> shaderInks;

// a text's foreground shader rect in its own points: the glyph ink expanded by
// one point and rounded outward to whole points rather than the paragraph's
// line box; false when a glyph has no outline
bool textShaderBounds(int slot, double dpr, double* out) {
    using namespace peach_paint;
    static peach_text_prepare::Plan plan;
    std::fill_n(out, 4, 0.0);
    if (auto* fonts = walkFonts ? walkFonts : callerFonts)
        peach_text::setFontCollection(sk_ref_sp(fonts));
    if (!plan.prepare(slot, dpr, doubles(slot)[kWidth])) return true;
    auto& ink = shaderInks[slot];
    if (ink.pointer != plan.pointer() || ink.key != plan.inputs.key || ink.width != plan.width) {
        ink.pointer = plan.pointer();
        ink.key = plan.inputs.key;
        ink.width = plan.width;
        ink.outline = true;
        if (plan.built.attributed) {
            const SkRect bounds = plan.built.attributed->inkBounds();
            ink.rect[0] = bounds.x(); ink.rect[1] = bounds.y();
            ink.rect[2] = bounds.width(); ink.rect[3] = bounds.height();
        } else if (const double* bounds = peach_paragraph_ink(peach::pointerLane(plan.built.paragraph.get()))) {
            std::copy_n(bounds, 4, ink.rect);
        } else {
            ink.outline = false;
        }
    }
    if (!ink.outline) return false;
    const double inkX = ink.rect[0], inkY = ink.rect[1], inkWidth = ink.rect[2], inkHeight = ink.rect[3];
    if (inkWidth == 0 || inkHeight == 0) {
        std::copy_n(ink.rect, 4, out);
        return true;
    }
    double geometry[peach_text_paint::kLanes];
    std::copy_n(plan.geometry.data(), peach_text_paint::kLanes, geometry);
    resolveTextGeometry(slot, plan.pointer(), bool(plan.built.attributed), geometry);
    // tightening's leading half tracking belongs to skparagraph, while the
    // native line starts at the text view origin
    double offsetX = plan.inputs.offsetX;
    if (policyLayoutFlag(slot, "_swiftUIText") || policyLayoutFlag(slot, "_uikitLabel"))
        offsetX -= plan.built.tighteningDelta / 2;
    const double safeDpr = std::isfinite(dpr) && dpr > 0 ? dpr : 1.0;
    // glyph floor bias affects paint only; the shader uses the shaped origin
    const double x = plan.inputs.pad.left + geometry[peach_text_paint::kClipOffset] + offsetX + 0.5 / safeDpr;
    const double y = plan.inputs.pad.top + plan.inputs.offsetY;
    const double left = std::floor(x + inkX - 1), top = std::floor(y + inkY - 1);
    out[0] = left;
    out[1] = top;
    out[2] = std::ceil(x + inkX + inkWidth + 1) - left;
    out[3] = std::ceil(y + inkY + inkHeight + 1) - top;
    return true;
}

struct DrawnBounds {
    double minX = INFINITY, minY = INFINITY, maxX = -INFINITY, maxY = -INFINITY;
    void grow(double x, double y, double width, double height) {
        minX = jsMin(minX, x);
        minY = jsMin(minY, y);
        maxX = jsMax(maxX, x + width);
        maxY = jsMax(maxY, y + height);
    }
};
enum DrawnStatus { kDrawnUnplaced = 0, kDrawnPlaced = 1, kDrawnNoOutline = -1, kDrawnNoSymbol = -2 };

// whether the filter is metal shader effects alone
bool metalFilterOnly(int slot) {
    const auto& ops = peach_style_store::effectRecord(slot).filterOps;
    if (!ops.empty()) {
        for (const auto& op : ops)
            if (static_cast<int>(op[0]) != peach_filter_ops::kMetal) return false;
        return true;
    }
    const auto& filter = peach_paint::policyStyle(slot, "_filter");
    if (filter.kind != peach_paint::kArray) return false;
    for (const auto& op : filter.elements)
        if (!peach_paint::policyText(op.get("type"), "metal-shader-effect")) return false;
    return true;
}

// kDrawnUnplaced when the subtree draws somewhere a rect walk cannot place
int growDrawnBounds(DrawnBounds& bounds, int slot, double x, double y, double dpr, bool root, int depth = 0) {
    using namespace peach_paint;
    if (depth >= 256) return kDrawnUnplaced;
    if ((nodeFacts(slot).flags & kNodeHidden) || peach_style_store::visualDisplay(slot) == 1)
        return kDrawnPlaced;
    if (!root) {
        if (peach_style_store::transformHasNonTranslate(slot)) return kDrawnUnplaced;
        double tx = 0, ty = 0;
        peach_style_store::transformFiniteTranslate(slot, tx, ty);
        x += tx;
        y += ty;
    }
    const double width = doubles(slot)[kWidth], height = doubles(slot)[kHeight];
    if (policyKind(slot, "text") || paintHoldsString(slot)) {
        double ink[4];
        if (!textShaderBounds(slot, dpr, ink)) return kDrawnNoOutline;
        if (ink[2] > 0 && ink[3] > 0) bounds.grow(x + ink[0], y + ink[1], ink[2], ink[3]);
        return kDrawnPlaced;
    }
    if (policyKind(slot, "svg-root")) {
        if (nodeProps(slot).get("sfSymbolImage").truthy()) {
            const auto content = peach_svg::symbolContent(slot, paintDevice.scale, x, y);
            if (!content) return kDrawnNoSymbol;
            bounds.grow((*content)[0], (*content)[1], (*content)[2], (*content)[3]);
            return kDrawnPlaced;
        }
        const auto& facts = styleFacts(slot);
        const auto* gx = facts.key(paintField("sfSymbolGlyphX"));
        const auto* gy = facts.key(paintField("sfSymbolGlyphY"));
        const auto* gw = facts.key(paintField("sfSymbolGlyphWidth"));
        const auto* gh = facts.key(paintField("sfSymbolGlyphHeight"));
        if (gx && gy && gw && gh && gx->value.kind == kNumber && gy->value.kind == kNumber &&
            gw->value.kind == kNumber && gh->value.kind == kNumber &&
            gw->value.number > 0 && gh->value.number > 0) {
            bounds.grow(x + gx->value.number, y + gy->value.number, gw->value.number, gh->value.number);
            return kDrawnPlaced;
        }
    }
    const bool clips = paintClips(slot);
    if (!policyKind(slot, "view") && !policyKind(slot, "portal-view")) {
        bounds.grow(x, y, width, height);
        return kDrawnPlaced;
    }
    // the effect rides its own view as a filter, which draws nothing itself
    const int flags = (clips ? 1 : 0) | (policyContext.usesLegacyShadows() ? 8 : 0) |
            (policyContext.elevationShadow ? 16 : 0) | (policyContext.dark ? 32 : 0) |
            (root && metalFilterOnly(slot) ? 64 : 0);
    if (!peach_style_store::boxPaintsAtMostFill(slot, slot, slot, slot, slot, flags) ||
        peach_style_store::borderFillVisible(slot) ||
        potentialPaintColor(paintStyleValue(slot, "backgroundColor")) ||
        peach_style_store::gradientLayerCount(slot) > 0)
        bounds.grow(x, y, width, height);
    DrawnBounds inner;
    DrawnBounds& into = clips ? inner : bounds;
    for (int child = ints(slot)[kFirstChild]; child >= 0; child = ints(child)[kNextSibling]) {
        if (policyRawText(child)) continue;
        const int status = growDrawnBounds(into, child, x + doubles(child)[kX], y + doubles(child)[kY], dpr, false, depth + 1);
        if (status != kDrawnPlaced) return status;
    }
    if (clips && inner.minX < inner.maxX && inner.minY < inner.maxY)
        bounds.grow(jsMax(x, inner.minX), jsMax(y, inner.minY),
                    jsMin(x + width, inner.maxX) - jsMax(x, inner.minX),
                    jsMin(y + height, inner.maxY) - jsMax(y, inner.minY));
    return kDrawnPlaced;
}

}  // namespace

// a SwiftUI colorEffect runs over what its content draws, not its layout box:
// the union of each drawn item's rect, an image's image rect, a shape's frame,
// a filled background's frame, nothing for a clear frame (RAN iOS 27,
// scripts/debug/metal-shaders/effect-bounds.swift). writes x, y, width and
// height in the slot's own points, the whole box when a descendant's transform
// goes beyond a translation; -1 when a text glyph has no outline and -2 for an
// invalid symbol image. the result lanes stay in wasm memory for the caller to read.
extern "C" EMSCRIPTEN_KEEPALIVE double* peach_color_effect_bounds_lanes() {
    static double lanes[4];
    return lanes;
}

extern "C" EMSCRIPTEN_KEEPALIVE int peach_color_effect_bounds(int slot, double dpr) {
    if (slot < 0) return kDrawnUnplaced;
    double* out = peach_color_effect_bounds_lanes();
    DrawnBounds bounds;
    const int status = growDrawnBounds(bounds, slot, 0, 0, dpr, true);
    if (status < 0) return status;
    const double* d = doubles(slot);
    if (status == kDrawnUnplaced) {
        out[0] = 0; out[1] = 0; out[2] = d[kWidth]; out[3] = d[kHeight];
    } else if (bounds.minX >= bounds.maxX || bounds.minY >= bounds.maxY) {
        std::fill_n(out, 4, 0.0);
    } else {
        out[0] = bounds.minX; out[1] = bounds.minY;
        out[2] = bounds.maxX - bounds.minX; out[3] = bounds.maxY - bounds.minY;
    }
    return 1;
}

extern "C" EMSCRIPTEN_KEEPALIVE double peach_scene_text(
        uint64_t node, int operation, double* data) {
    if (!data) return 0;
    if (operation == 19) {
        if (data[0] == 2 && !peach_scene_node_valid(node)) return 0;
        return peach_text_receipt::operation(node, data[0], data + 1);
    }
    if (operation == 16) {
        static std::vector<uint32_t> symbols;
        symbols = peach_text_overlay::symbols(peach::lanePointer<char16_t>(data[0]), data[1]);
        data[0] = symbols.size();
        return double(reinterpret_cast<uintptr_t>(symbols.data()));
    }
    if (operation == 18 && data[0] == 2) {
        auto picture = peach_text_overlay::record(data + 2);
        if (picture) {
            if (auto* target = peach::lanePointer<SkCanvas>(data[1])) target->drawPicture(picture);
        }
        return 1;
    }
    if (operation == 43)
        return double(reinterpret_cast<uintptr_t>(peach_text_input::cursorCommand(node, data)));
    if (operation >= 26 && operation <= 29) return peach_text::textRunsOperation(operation, data);
    if (operation >= 7 && operation <= 11) return peach_numeric_text::operation(node, operation, data);
    if (operation >= 13 && operation <= 15) return peach_line_break::operation(operation, data);
    if (operation >= 30 && operation <= 33 && !node) return peach_text::typographyOperation(-1, operation, data);
    if (operation == 24 || operation == 25) return peach_text::paragraphEditOperation(operation, data);
    if (operation >= 36 && operation <= 42 && !node) return peach_text::textMeasureOperation(-1, operation, data);
    if (!peach_scene_node_valid(node)) return 0;
    if (operation >= 30 && operation <= 33)
        return peach_text::typographyOperation(static_cast<int32_t>(node), operation, data);
    if (operation >= 36 && operation <= 42)
        return peach_text::textMeasureOperation(static_cast<int32_t>(node), operation, data);
    // building a paragraph places the node's children, which such a view places itself
    if (operation == 34 && peach_text::placesOwnChildren(node)) return 0;
    if (operation == 34 || operation == 35)
        return peach_text::paragraphBuildOperation(static_cast<uint32_t>(node), operation, data);
    if (operation == 20) {
        if (data[1] != 0)
            peach_text::setFontCollection(sk_ref_sp(peach::lanePointer<skia::textlayout::FontCollection>(data[1])));
        return textShaderBounds(static_cast<int32_t>(node), data[0], data) ? 1 : -1;
    }
    const int slot = static_cast<uint32_t>(node);
    auto& record = ensureTextRecord(slot);
    if (operation == 18 && data[0] == 5) return peach_text_prepare::hasOverlays(slot);
    if (operation == 18 && data[0] == 4)
        return prepareTextLeaf(node, slot, {peach::lanePointer<SkCanvas>(data[8]),
            data[6], data[7], data[2], data[1], data[3], data[4], data[9], int(data[5])});
    if (operation == 0 || operation == 1) {
        if (operation == 1) {
            record.geometryParagraph = static_cast<uintptr_t>(data[5]);
            record.geometryAttributed = data[6] != 0;
            record.geometryLive = record.geometryParagraph != 0;
            const auto geometry = peach_text_prepare::geometry(slot,data);
            std::copy_n(geometry.data(), 15, record.geometry);
        }
        if (!record.geometryLive) return 0;
        resolveTextGeometry(slot, record.geometryParagraph, record.geometryAttributed, record.geometry);
        std::copy_n(record.geometry, peach_text_paint::kLanes, data);
        return 1;
    }
    if (operation == 4) {
        if (peach_core_scene::sceneReplaysText(slot)) return 1;
        peach_text_input::prepareSelection(slot, data, record.selection);
        record.selectionLive = true;
        return 1;
    }
    // the inline attachments the text's paragraph placed: 5 sets data[0]
    // slots from the int32 buffer at data[1]; 6 writes the live count to
    // data[0] and returns their tags
    if (operation == 5) {
        peach_core_scene::setSceneInlineEmbeds(
                slot, peach::lanePointer<int32_t>(data[1]), static_cast<int>(data[0]));
        return 1;
    }
    if (operation == 6) {
        static std::vector<int> slots;
        static std::vector<int32_t> tags;
        peach_core_scene::sceneInlineEmbeds(slot, slots, &tags);
        data[0] = static_cast<double>(tags.size());
        return reinterpret_cast<uintptr_t>(tags.data());
    }
    return 0;
}


namespace peach_realization_paint {
bool current_text(uint64_t node, double dpr, double fontGeneration, double paintStamp) {
    if (!peach_scene_node_valid(node)) return false;
    const int slot = static_cast<uint32_t>(node);
    if (peach_paint::nodeFacts(slot).leafPaintStamp != paintStamp) return false;
    if (!textCurrent(slot, dpr, fontGeneration, 0)) return false;
    if (texts[slot]->realizationGeneration != doubles(slot)[kSubGen] ||
            texts[slot]->realizationFloor != peach_paint_floor()) return false;
    return !texts[slot]->overlay && !texts[slot]->direct;
}

int paint(uint64_t node, SkSurface* surface, bool glyph, double dpr, double scale, int flags) {
    if (!surface || !peach_scene_node_valid(node)) return 0;
    const int slot = static_cast<uint32_t>(node);
    auto* canvas = surface->getCanvas();
    if (!canvas) return 0;
    if (glyph) {
        const TextRecord* rec = textRecord(slot);
        if (!rec) return 0;
        drawText(canvas, *rec, 0, 0, scale, slot, dpr, flags);
        return 1;
    }
    const auto* record = imageRecord(slot);
    if (!record || !record->image) return 0;
    SkImage* patches[9];
    for (int i = 0; i < 9; ++i) patches[i] = record->patches[i].get();
    const double* geometry = doubles(slot);
    return peach_image_paint::draw(canvas, surface, record->lanes, record->image.get(),
            patches, 0, 0, geometry[kWidth], geometry[kHeight],
            record->lanes + peach_image_paint::kRadii, nullptr);
}
}
#endif
