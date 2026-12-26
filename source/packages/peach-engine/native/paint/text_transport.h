#pragma once
#include "../text/attributed_paragraph.h"
#include "include/core/SkPicture.h"
#include <span>
#include <string>
#include <vector>
namespace peach_text_transport {
std::vector<uint8_t> picture(const sk_sp<SkPicture>& picture, bool packRaster = false,
                             bool* hasEncodedImages = nullptr);
const std::string* pictureScope(int slot);
// a remote picture names its shared images in the receiving scene's asset scope
sk_sp<SkPicture> picture(const uint8_t* bytes, size_t length,
                         const std::string* remoteScope = nullptr, int waitingSlot = -1);
// a picture leaf record as a remote viewer receives it, its encoded images offered
// as shared scene rasters at the size it shows them at `pixelsPerPoint`; the
// leaf itself when it shares none. `provisional` says a draw names a coarser
// variant while the one it shows is made
std::span<const uint8_t> remotePicture(int slot, std::span<const uint8_t> leaf, std::vector<double>* offers,
                                       double pixelsPerPoint, bool* provisional);
std::vector<uint8_t> decorations(peach_text::AttributedParagraph* paragraph);
bool decorations(peach_text::AttributedParagraph* paragraph, const uint8_t* bytes, size_t length);
}

#include "text_draw.h"
#include "../core/text_record.h"
namespace peach_text_transport {
struct Archive {
    uintptr_t paragraph;
    bool attributed;
    const double* geometry;
    const double* selection;
    const peach_text_draw::Numeric& numeric;
    double inputTop, inputBottom;
    const double* placement;
    const double* placed;
    const sk_sp<SkPicture>& underlay;
    const std::vector<float>& lineShifts;
};
// a local capture reads paint without making it part of the authored scene
class LocalPaintScope {
public:
    LocalPaintScope();
    ~LocalPaintScope();
private:
    bool wasLocal_;
};

void archive(int slot, const Archive& input);
void dropImportedParagraphs(const skia::textlayout::FontCollection* fonts);
struct Imported {
    std::shared_ptr<skia::textlayout::Paragraph> paragraph;
    std::shared_ptr<peach_text::AttributedParagraph> attributed;
    sk_sp<SkPicture> overlay, underlay;
    std::vector<float> lineShifts;
    peach_text_draw::Numeric numeric;
    std::array<double, peach_text_record::kLanes> lanes{};
    std::vector<int32_t> embedTags;
    uint64_t revision = 0;
    double fontGeneration = -1;
    uint64_t layoutFontGeneration = 0;
    bool changed = false;
    bool prepare(const peach_text_record::View& record,
                 sk_sp<skia::textlayout::FontCollection> fonts, double generation, int slot);
    uintptr_t pointer() const { return attributed ? reinterpret_cast<uintptr_t>(attributed.get()) : reinterpret_cast<uintptr_t>(paragraph.get()); }
    void placeEmbeds(int slot) const;
};
}
