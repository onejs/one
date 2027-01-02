#include "text_transport.h"
#include "decoded_resource.h"
#include "remote_picture.h"
#include "image_paint.h"
#include "../core/paragraph_program.h"
#include "../core/scene_record_types.h"
#include "../core/scene_stream.h"
#include "../image/image_node_lifecycle.h"
#include "include/core/SkData.h"
#include "include/core/SkColorSpace.h"
#include "../core/node_record_columns.h"
#include "../core/scene_slots.h"
#include "../text/font_extras.h"
#include "../text/grapheme_boundaries.h"
#include "../text/paragraph_build.h"
#include "../text/selection_geometry.h"
#include "../pointer_lane.h"
#include "../scene_table.h"
#include "include/core/SkPixmap.h"
#include "include/core/SkSerialProcs.h"
#include "include/utils/SkNWayCanvas.h"
#include "include/core/SkPictureRecorder.h"
#include "include/core/SkStream.h"

extern "C" int peach_is_constrained_memory();
#include "include/core/SkTypeface.h"
#include "src/core/SkChecksum.h"
#include "src/core/SkFontDescriptor.h"
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstring>
#include <list>
#include <mutex>
#include <unordered_map>
#include <utility>

namespace peach_text_transport {
namespace {
void append(std::vector<uint8_t>& bytes, const void* data, size_t size) {
    const auto at = bytes.size();
    bytes.resize(at + size);
    if (size) std::memcpy(bytes.data() + at, data, size);
}
void blob(std::vector<uint8_t>& bytes, const void* data, size_t size) {
    const uint32_t count = size;
    append(bytes, &count, 4);
    append(bytes, data, size);
}
struct Reader {
    const uint8_t* bytes;
    size_t left;
    const uint8_t* take(size_t size) {
        if (size > left) return nullptr;
        const auto out = bytes;
        bytes += size; left -= size;
        return out;
    }
    const uint8_t* blob(size_t& size) {
        const auto head = take(4);
        if (!head) return nullptr;
        uint32_t count;
        std::memcpy(&count, head, 4);
        size = count;
        return take(size);
    }
};
}
std::vector<uint8_t> picture(const sk_sp<SkPicture>& picture, bool packRaster,
                             bool* hasEncodedImages) {
    if (!picture) return {};
    struct ImageEncoding {
        bool packRaster;
        bool* hasEncodedImages;
    } encoding{packRaster, hasEncodedImages};
    SkSerialProcs procs;
    procs.fImageCtx = &encoding;
    procs.fImageProc = [](SkImage* image, void* context) -> sk_sp<const SkData> {
        const auto& encoding = *static_cast<const ImageEncoding*>(context);
        if (encoding.hasEncodedImages) {
            if (auto encoded = image->refEncodedData()) {
                *encoding.hasEncodedImages = true;
                return encoded;
            }
        }
        return peach_image_paint::rasterImage(image, encoding.packRaster);
    };
    procs.fTypefaceProc = [](SkTypeface* face, void*) -> sk_sp<const SkData> {
        if (!face || !peach_text::fontCollection()) return nullptr;
        SkString family;
        face->getFamilyName(&family);
        // every viewer bundles sf pro, its companions and color emoji, loading the rest on a
        // picture's first miss (typeface below); omit their sfnt payloads, which every
        // picture would otherwise repeat, and resolve the exact variation from the viewer's face
        if (peach_text::viewerLoadsFace(family.c_str(),
                                        face->fontStyle().slant() != SkFontStyle::kUpright_Slant)) {
            bool isLocal = false;
            SkFontDescriptor desc;
            face->getFontDescriptor(&desc, &isLocal);
            // SkTypeface::serialize(kDontIncludeData) omits variation axes; keep
            // them on the descriptor so cloned wght/opsz faces preserve weight.
            int numAxes = face->getVariationDesignPosition({});
            if (numAxes > 0) {
                numAxes = face->getVariationDesignPosition(
                    {desc.setVariationCoordinates(numAxes), static_cast<size_t>(numAxes)});
                if (numAxes <= 0) desc.setVariationCoordinates(0);
            }
            SkDynamicMemoryWStream stream;
            return desc.serialize(&stream) ? stream.detachAsData() : nullptr;
        }
        return nullptr;
    };
    const auto data = picture->serialize(&procs);
    if (!data) return {};
    return {data->bytes(), data->bytes() + data->size()};
}
namespace {
// identical serialized typefaces resolve to one SkTypeface, so decoding a picture
// again reuses its FreeType face and glyph strikes instead of reopening the font.
// baseFaces caches each unique embedded font stream so variable font clones reuse
// one FT_Face via makeClone instead of calling sfnt_init_face per variation.
constexpr size_t kTypefaceEntries = 512;
constexpr size_t kBaseTypefaceEntries = 64;
constexpr size_t kTypefaceBytes = 64 << 20;
struct TypefaceKey {
    uint64_t hash;
    size_t size;
    uint32_t base = 0;
    bool operator==(const TypefaceKey&) const = default;
};
struct TypefaceKeyHash {
    size_t operator()(const TypefaceKey& key) const { return key.hash ^ key.size ^ key.base; }
};
sk_sp<SkTypeface> typeface(SkStream& stream, void* context) {
    static std::mutex lock;
    static std::unordered_map<TypefaceKey, sk_sp<SkTypeface>, TypefaceKeyHash> faces;
    static std::unordered_map<TypefaceKey, sk_sp<SkTypeface>, TypefaceKeyHash> baseFaces;
    static size_t bytes = 0;
    static int generation = -1;
    const auto* base = static_cast<const uint8_t*>(stream.getMemoryBase());
    const size_t start = stream.getPosition();
    SkFontDescriptor descriptor;
    if (!base || !SkFontDescriptor::Deserialize(&stream, &descriptor, nullptr)) return nullptr;
    const size_t end = stream.getPosition();
    if (end < start) return nullptr;
    // a registered alias can name different font files in two live viewers
    sk_sp<SkTypeface> registered;
    if (!descriptor.hasStream() && !peach_text::viewerLoadsFace(
            descriptor.getFamilyName(), descriptor.getStyle().slant() != SkFontStyle::kUpright_Slant))
        registered = peach_text::pictureAlias(descriptor.getFamilyName(), descriptor.getStyle());
    const TypefaceKey key{SkChecksum::Hash64(base + start, end - start), end - start,
                          registered ? registered->uniqueID() : 0};
    std::lock_guard guard(lock);
    if (generation != peach_image_kit_version()) {
        faces.clear();
        baseFaces.clear();
        bytes = 0;
        generation = peach_image_kit_version();
    }
    if (const auto found = faces.find(key); found != faces.end()) return found->second;
    sk_sp<SkTypeface> face;
    size_t chargeBytes = 256;
    if (!descriptor.hasStream()) {
        if (registered) {
            face = descriptor.getVariationCoordinateCount() || descriptor.getCollectionIndex()
                ? registered->makeClone(descriptor.getFontArguments()) : registered;
            if (face && face->fontStyle() != descriptor.getStyle()) face.reset();
        } else if (auto collection = peach_text::fontCollection()) {
            const SkString family(descriptor.getFamilyName());
            const auto matched = collection->findTypefaces({family}, descriptor.getStyle());
            // the collection answers an unregistered family with its default face,
            // whose glyph ids are not the picture's
            SkString matchedFamily;
            if (!matched.empty() && matched[0]) matched[0]->getFamilyName(&matchedFamily);
            // nor is an upright face's for an italic one before its companion loads
            if (!matchedFamily.isEmpty() && matchedFamily == family &&
                matched[0]->fontStyle().slant() == descriptor.getStyle().slant()) {
                face = descriptor.getVariationCoordinateCount() > 0 ||
                        descriptor.getCollectionIndex() != 0
                    ? matched[0]->makeClone(descriptor.getFontArguments())
                    : matched[0];
                if (!face) face = matched[0];
            }
        }
        // a bundled face a picture names loads on its first miss; the font host
        // repaints once it registers
        if (!face)
            peach_text::requestPictureFace(
                descriptor.getFamilyName(),
                descriptor.getStyle().slant() != SkFontStyle::kUpright_Slant);
        if (!face && context) *static_cast<bool*>(context) = true;
    } else {
        auto fontStream = descriptor.detachStream();
        const void* streamMem = fontStream ? fontStream->getMemoryBase() : nullptr;
        const size_t streamLen = fontStream ? fontStream->getLength() : 0;
        if (streamMem && streamLen > 0) {
            const TypefaceKey streamKey{
                SkChecksum::Hash64(streamMem, streamLen) ^
                    (static_cast<uint64_t>(descriptor.getCollectionIndex()) * 0x9e3779b97f4a7c15ull),
                streamLen};
            const bool hasArgs = descriptor.getVariationCoordinateCount() > 0 ||
                                 descriptor.getPaletteEntryOverrideCount() > 0 ||
                                 descriptor.getSyntheticBold() ||
                                 descriptor.getSyntheticOblique();
            sk_sp<SkTypeface> baseFace;
            if (const auto bf = baseFaces.find(streamKey); bf != baseFaces.end()) {
                baseFace = bf->second;
            } else {
                if (!hasArgs) {
                    SkMemoryStream record(base + start, key.size, false);
                    baseFace = SkTypeface::MakeDeserialize(&record, nullptr);
                } else {
                    SkFontDescriptor baseDesc;
                    baseDesc.setFamilyName(descriptor.getFamilyName());
                    baseDesc.setStyle(descriptor.getStyle());
                    baseDesc.setFactoryId(descriptor.getFactoryId());
                    baseDesc.setCollectionIndex(descriptor.getCollectionIndex());
                    baseDesc.setStream(std::move(fontStream));
                    SkDynamicMemoryWStream out;
                    baseDesc.serialize(&out);
                    auto serialized = out.detachAsStream();
                    if (serialized) baseFace = SkTypeface::MakeDeserialize(serialized.get(), nullptr);
                }
                if (baseFace && streamLen <= kTypefaceBytes) {
                    if (baseFaces.size() >= kBaseTypefaceEntries || bytes + streamLen > kTypefaceBytes) {
                        baseFaces.clear();
                        faces.clear();
                        bytes = 0;
                    }
                    baseFaces.emplace(streamKey, baseFace);
                    chargeBytes = streamLen;
                }
            }
            if (baseFace) {
                face = hasArgs ? baseFace->makeClone(descriptor.getFontArguments()) : baseFace;
                if (!face) face = baseFace;
            }
        }
        if (!face) {
            SkMemoryStream record(base + start, key.size, false);
            face = SkTypeface::MakeDeserialize(&record, nullptr);
            chargeBytes = key.size;
        }
    }
    if (!face || chargeBytes > kTypefaceBytes) return face;
    if (faces.size() >= kTypefaceEntries || bytes + chargeBytes > kTypefaceBytes) {
        faces.clear();
        if (bytes + chargeBytes > kTypefaceBytes) {
            baseFaces.clear();
            bytes = 0;
        }
    }
    faces.emplace(key, face);
    bytes += chargeBytes;
    return face;
}
}
const std::string* pictureScope(int slot) {
#if defined(__EMSCRIPTEN__) && !defined(PEACH_GUEST)
    return peach_core_scene::remoteImageScope(slot);
#else
    return nullptr;
#endif
}

namespace {
sk_sp<SkPicture> rejectedPicture() {
    // a null picture means a resource is pending and schedules another attempt.
    static const auto empty = [] {
        SkDebugf("peach: skipped an invalid or over-budget remote picture\n");
        return SkPicture::MakePlaceholder(SkRect::MakeEmpty());
    }();
    return empty;
}
}  // namespace

sk_sp<SkPicture> picture(const uint8_t* bytes, size_t length, const std::string* remoteScope,
                         int waitingSlot) {
    if (remoteScope && length > peach_core_scene::SceneStream::kMaxBytes) return rejectedPicture();
    static constexpr char kPictureCategory[] = "peach scene picture";
    return peach_decoded_resource::get<SkPicture>(bytes, length, kPictureCategory, [&] {
        struct Images {
            const std::string* scope;
            int waitingSlot;
            bool missing = false;
            bool rejected = false;
        } images{remoteScope, waitingSlot};
        SkDeserialProcs procs;
        procs.fImageCtx = &images;
        procs.fImageProc = [](const void* bytes, size_t length, std::optional<SkAlphaType>,
                              void* context) -> sk_sp<SkImage> {
            auto& images = *static_cast<Images*>(context);
            if (const auto uri = peach_image_paint::pictureImageReference(bytes, length);
                !uri.empty()) {
#if defined(__EMSCRIPTEN__) && !defined(PEACH_GUEST)
                if (images.scope)
                    if (auto image = peach_image::sharedSceneRaster(*images.scope, uri)) return image;
#endif
                images.missing = true;
                return nullptr;
            }
            if (auto image = peach_image_paint::rasterImage(bytes, length)) return image;
            if (images.scope && !peach_image_paint::validPictureImageSize(bytes, length)) {
                images.rejected = true;
                return nullptr;
            }
#if defined(__EMSCRIPTEN__) && !defined(PEACH_GUEST)
            bool pending = false;
            auto image = peach_image_paint::compositorPictureImage(bytes, length,
                                                                   images.waitingSlot, pending);
            images.missing |= pending;
            return image;
#else
            return peach_image_paint::encodedPictureImage(bytes, length);
#endif
        };
        procs.fTypefaceCtx = &images.missing;
        procs.fTypefaceStreamProc = typeface;
        // perf: a map that changes every race left 110 unused pictures behind each time, 12.7 MiB
        // after 16 races on an iPhone Air, and the shared cache keeps 64 MiB of them.
        static std::atomic<uint32_t> decoded{0};
        if (decoded.fetch_add(1, std::memory_order_relaxed) % 128 == 127)
            peach_decoded_resource::dropIdle<SkPicture>(kPictureCategory);
        auto picture = SkPicture::MakeFromData(bytes, length, &procs);
        if (remoteScope && (images.rejected || !picture ||
                            (!images.missing && !RemotePicture::accepts(*picture))))
            return rejectedPicture();
        return images.missing ? nullptr : picture;
    }, [length](const SkPicture& picture) {
        return std::max(length, picture.approximateBytesUsed());
    }, remoteScope);
}
#if defined(__EMSCRIPTEN__) && !defined(PEACH_GUEST)
namespace {
// re-records a remote picture with each draw of a shared image naming the variant
// its drawn size needs at the viewer's pixels per point, its source rect scaled
// onto the variant's pixels. nested pictures play through it so their draws do too
class RemoteImageCanvas final : public SkNWayCanvas {
public:
    RemoteImageCanvas(SkCanvas* target, const SkRect& bounds,
                      peach_image_paint::RemotePictureImages& images, double pixelsPerPoint)
        : SkNWayCanvas(0, 0), images_(images), pixelsPerPoint_(pixelsPerPoint) {
        resetCanvas(bounds.roundOut());
        addCanvas(target);
    }

private:
    void onDrawImage2(const SkImage* image, SkScalar x, SkScalar y, const SkSamplingOptions& sampling,
                      const SkPaint* paint) override {
        if (!image) return;
        onDrawImageRect2(image, SkRect::Make(image->bounds()),
                         SkRect::MakeXYWH(x, y, image->width(), image->height()), sampling, paint,
                         kFast_SrcRectConstraint);
    }
    void onDrawImageRect2(const SkImage* image, const SkRect& src, const SkRect& dst,
                          const SkSamplingOptions& sampling, const SkPaint* paint,
                          SrcRectConstraint constraint) override {
        if (!image) return;
        const auto matrix = getLocalToDeviceAs3x3();
        const float scale = matrix.hasPerspective() || src.isEmpty()
            ? INFINITY
            : matrix.getMaxScale() * float(pixelsPerPoint_) *
                  std::max(dst.width() / src.width(), dst.height() / src.height());
        if (image->width() > 0 && image->height() > 0) {
            if (const auto variant = images_.draw(image, scale)) {
                const float x = float(variant->width()) / image->width();
                const float y = float(variant->height()) / image->height();
                SkNWayCanvas::onDrawImageRect2(
                    variant.get(), SkRect::MakeLTRB(src.fLeft * x, src.fTop * y, src.fRight * x, src.fBottom * y),
                    dst, sampling, paint, constraint);
                return;
            }
        }
        SkNWayCanvas::onDrawImageRect2(image, src, dst, sampling, paint, constraint);
    }
    void onDrawPicture(const SkPicture* picture, const SkMatrix* matrix, const SkPaint* paint) override {
        SkCanvas::onDrawPicture(picture, matrix, paint);
    }

    peach_image_paint::RemotePictureImages& images_;
    double pixelsPerPoint_;
};
}  // namespace

std::span<const uint8_t> remotePicture(int slot, std::span<const uint8_t> leaf, std::vector<double>* rasterOffers,
                                       double pixelsPerPoint, bool* provisional) {
    peach_scene_svg_picture_record header;
    if (leaf.size() < sizeof header) return leaf;
    std::memcpy(&header, leaf.data(), sizeof header);
    if (header.flags & PEACH_SCENE_PICTURE_SHARED_IMAGES) {
        if (auto* source = peach_image_paint::PictureSource::at(slot))
            return source->publish(leaf, rasterOffers);
        return leaf;
    }
    if (!rasterOffers || !std::isfinite(pixelsPerPoint) || pixelsPerPoint <= 0) return leaf;
    auto& offers = *rasterOffers;
    if ((!(header.flags & PEACH_SCENE_PICTURE_ENCODED_IMAGES) && header.bytes < (4 << 10)) ||
        header.bytes > leaf.size() - sizeof header)
        return leaf;
    peach_image_paint::RemotePictureImages images{offers};
    SkDeserialProcs read;
    read.fImageCtx = &images;
    read.fImageProc = [](const void* bytes, size_t length, std::optional<SkAlphaType>, void* context) {
        return static_cast<peach_image_paint::RemotePictureImages*>(context)->read(bytes, length);
    };
    // a face this viewer has yet to load stays named, never recorded as the default face
    bool missingFace = false;
    read.fTypefaceCtx = &missingFace;
    read.fTypefaceStreamProc = typeface;
    const auto source = SkPicture::MakeFromData(leaf.data() + sizeof header, header.bytes, &read);
    if (!source || missingFace || !images.sources()) return leaf;
    const size_t offered = offers.size();
    SkPictureRecorder recorder;
    {
        RemoteImageCanvas canvas(recorder.beginRecording(source->cullRect()), source->cullRect(),
                                 images, pixelsPerPoint);
        source->playback(&canvas);
    }
    const auto shared = recorder.finishRecordingAsPicture();
    if (offers.size() == offered) return leaf;
    bool encodedImages = false;
    const auto encoded = picture(shared, true, &encodedImages);
    static std::vector<uint8_t> out;
    header.bytes = uint32_t(encoded.size());
    header.flags |= PEACH_SCENE_PICTURE_SHARED_IMAGES;
    out.resize(sizeof header + encoded.size());
    std::memcpy(out.data(), &header, sizeof header);
    std::copy(encoded.begin(), encoded.end(), out.begin() + sizeof header);
    if (provisional) *provisional = images.provisional();
    return out;
}
#endif
std::vector<uint8_t> decorations(peach_text::AttributedParagraph* paragraph) {
    if (!paragraph) return {};
    std::vector<uint8_t> bytes;
    const uint32_t count = paragraph->decorations().size();
    append(bytes, &count, 4);
    for (const auto& decoration : paragraph->decorations()) {
        const double values[21] = {
            double(decoration.background), double(decoration.quote), double(decoration.backgroundKey),
            decoration.backgroundColor.fR, decoration.backgroundColor.fG, decoration.backgroundColor.fB, decoration.backgroundColor.fA,
            decoration.quoteColor.fR, decoration.quoteColor.fG, decoration.quoteColor.fB, decoration.quoteColor.fA,
            decoration.markerColor.fR, decoration.markerColor.fG, decoration.markerColor.fB, decoration.markerColor.fA,
            decoration.radius, decoration.quoteWidth, decoration.referenceHeight,
            double(decoration.markerKind), decoration.size, decoration.gap};
        append(bytes, values, sizeof values);
        const auto* program = peach_paragraph_program::remembered(decoration.marker.get());
        blob(bytes, program ? program->data() : nullptr, program ? program->size() : 0);
        const auto pixels = decoration.image ? peach_image_paint::rasterImage(decoration.image.get()) : nullptr;
        blob(bytes, pixels ? pixels->data() : nullptr, pixels ? pixels->size() : 0);
    }
    return bytes;
}
bool decorations(peach_text::AttributedParagraph* paragraph, const uint8_t* bytes, size_t length) {
    if (!paragraph) return false;
    if (!length) return true;
    if (!bytes) return false;
    Reader reader{bytes, length};
    const auto head = reader.take(4);
    if (!head) return false;
    uint32_t count;
    std::memcpy(&count, head, 4);
    if (count > reader.left / (21 * 8 + 8)) return false;
    auto& decorations = paragraph->decorations();
    decorations.resize(count);
    for (auto& decoration : decorations) {
        double values[21];
        const auto data = reader.take(sizeof values);
        if (!data) return false;
        std::memcpy(values, data, sizeof values);
        decoration.background = values[0]; decoration.quote = values[1]; decoration.backgroundKey = values[2];
        const auto color = [&](int at) { return SkColor4f{float(values[at]),float(values[at+1]),float(values[at+2]),float(values[at+3])}; };
        decoration.backgroundColor = color(3); decoration.quoteColor = color(7); decoration.markerColor = color(11);
        decoration.radius = values[15]; decoration.quoteWidth = values[16]; decoration.referenceHeight = values[17];
        decoration.markerKind = values[18]; decoration.size = values[19]; decoration.gap = values[20];
        size_t size = 0;
        const auto program = reader.blob(size);
        if (!program) return false;
        if (size) {
            int status = 0;
            decoration.marker = paragraph->markerProgram(program, size, status);
            if (!decoration.marker) return false;
        }
        const auto pixels = reader.blob(size);
        if (!pixels) return false;
        if (size) {
            decoration.image = peach_image_paint::rasterImage(pixels, size);
            if (!decoration.image) return false;
        }
    }
    return reader.left == 0;
}
}

namespace peach_text_transport {
namespace {
thread_local bool localPaint = false;
}
LocalPaintScope::LocalPaintScope() : wasLocal_(std::exchange(localPaint, true)) {}
LocalPaintScope::~LocalPaintScope() { localPaint = wasLocal_; }

void archive(int slot, const Archive& input) {
    if (localPaint) return;
    if (peach_core_scene::sceneImported(slot) && !peach_core_scene::sceneRepublishing()) return;
    const auto* data = input.placement;
    namespace portable = peach_text_record;
    const uint64_t previousRevision = portable::read(slot).revision;
    const auto publishChange = [&] {
        if (portable::read(slot).revision == previousRevision) return;
        auto& table = peach_core_scene::sceneSlots();
        if (slot < 0 || static_cast<size_t>(slot) >= table.capacity()) return;
        const auto handle = table.handle(slot);
        if (table.record(handle)) table.markWire(handle, ++table.clocks[2], false, false);
    };
    const auto* paragraph = reinterpret_cast<const void*>(input.paragraph);
    const auto* program = peach_text::paragraphWaitingForFont(slot) ? nullptr
            : peach_paragraph_program::remembered(paragraph);
    if (!program) {
        portable::clear(slot);
        publishChange();
        return;
    }
    auto* rich = input.attributed ? peach::lanePointer<peach_text::AttributedParagraph>(data[0]) : nullptr;
    auto* plain = rich ? nullptr : peach::lanePointer<skia::textlayout::Paragraph>(data[0]);
    if (!rich && !plain) {
        portable::clear(slot);
        publishChange();
        return;
    }
    double lanes[portable::kLanes] = {};
    std::copy_n(input.geometry, 10, lanes);
    lanes[10] = data[3]; lanes[11] = data[4]; lanes[12] = data[5];
    lanes[13] = rich ? rich->width() : plain->getMaxWidth();
    if (const auto* source = input.selection) {
        auto* selection = lanes + portable::kSelection;
        selection[1] = source[34] ? peach_text::kTextViewSpan
                : source[33] ? peach_text::kTextFieldSpan : peach_text::kLineSpan;
        std::copy_n(source + 2, portable::kSelectionLanes - 2, selection + 2);
    }
    const auto& numeric = input.numeric;
    const double config[] = {double(numeric.enabled), numeric.fontSize, numeric.speed, numeric.delay,
            numeric.direction, numeric.now, input.inputTop, input.inputBottom};
    std::copy_n(config, 8, lanes + portable::kNumeric);
    lanes[portable::kAttributed] = rich ? 1 : 0;
    std::copy_n(input.geometry + 10, 5, lanes + portable::kResolvedGeometry);
    std::copy_n(input.placed, 8, lanes + portable::kPlaced);
    std::array<std::vector<uint8_t>, portable::kParts> parts;
    parts[portable::program] = *program;
    parts[portable::overlay] = peach_text_transport::picture(sk_ref_sp(peach::lanePointer<SkPicture>(data[6])));
    parts[portable::decorations] = peach_text_transport::decorations(rich);
    if (rich) {
        const auto& mode = rich->ellipsize();
        parts[portable::ellipsize].assign(mode.begin(), mode.end());
    }
    const auto copyText = [&](portable::Part part, const std::u16string& text) {
        auto& bytes = parts[part];
        bytes.resize(text.size() * 2);
        if (!bytes.empty()) std::memcpy(bytes.data(), text.data(), bytes.size());
    };
    copyText(portable::numericText, numeric.text);
    copyText(portable::numericKey, numeric.key);
    std::vector<int> slots;
    std::vector<int32_t> tags;
    peach_core_scene::sceneInlineEmbeds(slot, slots, &tags);
    auto& embeds = parts[portable::embeds];
    embeds.resize(tags.size() * 4);
    if (!embeds.empty()) std::memcpy(embeds.data(), tags.data(), embeds.size());
    parts[portable::underlay] = picture(input.underlay);
    auto& shifts = parts[portable::lineShifts];
    shifts.resize(input.lineShifts.size() * sizeof(float));
    if (!shifts.empty()) std::memcpy(shifts.data(), input.lineShifts.data(), shifts.size());
    portable::place(slot, lanes, parts);
    publishChange();
}

namespace {
struct ImportedParagraphCache {
    static constexpr size_t kMaxEntries = 512;
    struct Entry {
        std::shared_ptr<skia::textlayout::Paragraph> paragraph;
        std::shared_ptr<peach_text::AttributedParagraph> attributed;
    };
    uint64_t layoutGen = 0;
    std::list<std::pair<std::string, Entry>> lru;
    std::unordered_map<std::string_view, std::list<std::pair<std::string, Entry>>::iterator> index;
    std::string scratchKey;

    void syncGen(uint64_t gen) {
        if (layoutGen == gen) return;
        index.clear();
        lru.clear();
        layoutGen = gen;
    }

    const std::string& makeKey(const skia::textlayout::FontCollection* fonts, bool attributed,
                               double width, const uint8_t* prog, size_t progSize,
                               const uint8_t* ellip, size_t ellipSize,
                               const uint8_t* dec, size_t decSize) {
        scratchKey.clear();
        const uintptr_t fp = reinterpret_cast<uintptr_t>(fonts);
        const uint8_t attrByte = attributed ? 1 : 0;
        const uint32_t sizes[3] = {
            static_cast<uint32_t>(progSize),
            static_cast<uint32_t>(attributed ? ellipSize : 0),
            static_cast<uint32_t>(attributed ? decSize : 0),
        };
        scratchKey.reserve(sizeof fp + 1 + sizeof width + sizeof sizes +
                           sizes[0] + sizes[1] + sizes[2]);
        scratchKey.append(reinterpret_cast<const char*>(&fp), sizeof fp);
        scratchKey.push_back(static_cast<char>(attrByte));
        scratchKey.append(reinterpret_cast<const char*>(&width), sizeof width);
        scratchKey.append(reinterpret_cast<const char*>(sizes), sizeof sizes);
        if (sizes[0]) scratchKey.append(reinterpret_cast<const char*>(prog), sizes[0]);
        if (sizes[1]) scratchKey.append(reinterpret_cast<const char*>(ellip), sizes[1]);
        if (sizes[2]) scratchKey.append(reinterpret_cast<const char*>(dec), sizes[2]);
        return scratchKey;
    }

    Entry* find(const std::string& key) {
        const auto it = index.find(key);
        if (it == index.end()) return nullptr;
        lru.splice(lru.begin(), lru, it->second);
        return &it->second->second;
    }

    void put(const std::string& key, Entry entry) {
        if (const auto it = index.find(key); it != index.end()) {
            it->second->second = std::move(entry);
            lru.splice(lru.begin(), lru, it->second);
            return;
        }
        const size_t maxEntries = peach_is_constrained_memory() ? 128 : kMaxEntries;
        while (lru.size() >= maxEntries) {
            index.erase(lru.back().first);
            lru.pop_back();
        }
        lru.emplace_front(key, std::move(entry));
        index.emplace(std::string_view(lru.front().first), lru.begin());
    }

    void dropFonts(const skia::textlayout::FontCollection* fonts) {
        if (!fonts || lru.empty()) return;
        const uintptr_t fp = reinterpret_cast<uintptr_t>(fonts);
        for (auto it = lru.begin(); it != lru.end(); ) {
            if (it->first.size() >= sizeof fp &&
                std::memcmp(it->first.data(), &fp, sizeof fp) == 0) {
                index.erase(it->first);
                it = lru.erase(it);
            } else {
                ++it;
            }
        }
    }
};

ImportedParagraphCache& importedParagraphCache() {
    static thread_local ImportedParagraphCache cache;
    return cache;
}
}  // namespace

void dropImportedParagraphs(const skia::textlayout::FontCollection* fonts) {
    importedParagraphCache().dropFonts(fonts);
}

bool Imported::prepare(const peach_text_record::View& program,
                       sk_sp<skia::textlayout::FontCollection> fonts, double generation, int slot) {
    namespace portable = peach_text_record;
    const double* placement = program.lanes();
    if (!placement || !fonts) return false;
    const bool attributed = placement[portable::kAttributed] != 0;
    const uint64_t layoutGen = peach_text::fontLayoutGeneration();
    changed = revision != program.revision || fontGeneration != generation ||
            layoutFontGeneration != layoutGen || (attributed ? !this->attributed : !paragraph);
    if (!changed) return true;
    std::copy_n(placement,portable::kLanes,lanes.data());
    paragraph.reset(); this->attributed.reset();
    auto& paragraphCache = importedParagraphCache();
    paragraphCache.syncGen(layoutGen);
    const std::string& cacheKey = paragraphCache.makeKey(
            fonts.get(), attributed, placement[13],
            program.part(portable::program), program.size(portable::program),
            program.part(portable::ellipsize), program.size(portable::ellipsize),
            program.part(portable::decorations), program.size(portable::decorations));
    if (auto* cached = paragraphCache.find(cacheKey)) {
        paragraph = cached->paragraph;
        this->attributed = cached->attributed;
    } else {
        const peach_text::LazyFontScope fontWaiter(peach_core_scene::sceneSlots().handle(slot));
        const uint32_t missBefore = peach_text::lazyFontMissCount();
        if (attributed) {
            std::vector<uint8_t> bytes(program.part(portable::program),
                    program.part(portable::program) + program.size(portable::program));
            const auto* mode = program.part(portable::ellipsize);
            auto built = peach_text::readAttributedParagraph(fonts,
                    reinterpret_cast<uintptr_t>(bytes.data()), bytes.size(),
                    std::string(reinterpret_cast<const char*>(mode), program.size(portable::ellipsize)),
                    [](const std::u16string& text) {
                        int status = 0;
                        const auto boundaries = peach_text::graphemeBoundaries(text, status);
                        return std::vector<uint32_t>(boundaries.begin(), boundaries.end());
                    });
            if (!built) return false;
            built->layout(placement[13]);
            if (!peach_text_transport::decorations(built.get(),
                    program.part(portable::decorations), program.size(portable::decorations))) return false;
            this->attributed = std::move(built);
        } else {
            paragraph = peach_text::buildProgram(fonts, program.part(portable::program),
                    program.size(portable::program));
            if (!paragraph) return false;
            paragraph->layout(placement[13]);
        }
        if (peach_text::lazyFontMissCount() == missBefore) {
            paragraphCache.put(cacheKey, {paragraph, this->attributed});
        }
    }
    const auto* scope = program.size(portable::overlay) || program.size(portable::underlay)
        ? pictureScope(slot) : nullptr;
    overlay = peach_text_transport::picture(program.part(portable::overlay),
            program.size(portable::overlay), scope, slot);
    if (program.size(portable::overlay) && !overlay) return false;

    underlay = picture(program.part(portable::underlay), program.size(portable::underlay), scope, slot);
    if (program.size(portable::underlay) && !underlay) return false;
    const size_t count = program.size(portable::lineShifts) / sizeof(float);
    if (count && (!paragraph || count != paragraph->lineNumber())) return false;
    lineShifts.resize(count);
    if (count) std::memcpy(lineShifts.data(), program.part(portable::lineShifts), count * sizeof(float));

    const auto text = [&](portable::Part part) {
        std::u16string value(program.size(part) / 2, 0);
        if (!value.empty()) std::memcpy(value.data(), program.part(part), program.size(part));
        return value;
    };
    numeric.text = text(portable::numericText);
    numeric.key = text(portable::numericKey);
    const double* configLanes = placement + portable::kNumeric;
    double config[] = {configLanes[0], peach::pointerLane(numeric.text.data()),
            double(numeric.text.size()), peach::pointerLane(numeric.key.data()),
            double(numeric.key.size()), configLanes[1], configLanes[2], configLanes[3], configLanes[4], configLanes[5]};
    numeric.set(config);

    embedTags.resize(program.size(portable::embeds)/4);
    if (!embedTags.empty()) std::memcpy(embedTags.data(),program.part(portable::embeds),program.size(portable::embeds));

    revision = program.revision; fontGeneration = generation; layoutFontGeneration = layoutGen;
    return true;
}
void Imported::placeEmbeds(int slot) const {
    if (slot < 0 || !peach_scene::scene_integers) return;
    std::vector<int32_t> embeds;
    const auto integer = [](int at,int lane) { return peach_scene::scene_integers[at * peach_scene::kI32Stride + lane]; };
    const auto find = [&](auto&& self,int parent,int tag,int depth) -> int {
        if (depth > 128) return -1;
        int steps = 0;
        for (int child = integer(parent,peach_scene::kFirstChild); child >= 0 && steps < 4096; child = integer(child,peach_scene::kNextSibling), ++steps) {
            if (integer(child,peach_scene::kTag) == tag) return child;
            const int found = self(self,child,tag,depth + 1);
            if (found >= 0) return found;
        }
        return -1;
    };
    for (const int tag : embedTags) {
        const int found = find(find,slot,tag,0);
        if (found >= 0) embeds.push_back(found);
    }
    peach_core_scene::setSceneInlineEmbeds(slot,embeds.data(),embeds.size());
}
}
