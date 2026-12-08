#pragma once
#include "../text/paragraph_build.h"
#include <array>
#include <string_view>
#include <unordered_set>
#include "include/core/SkMatrix.h"
#include "text_draw.h"

namespace peach_text_prepare {
#ifdef PEACH_GUEST
sk_sp<SkImage> rasterizeGuestBitmapEmoji(std::u16string_view text, double size, double dpr, bool system, double* raster);
#endif
bool hasOverlays(int slot);
std::array<double,15> geometry(int slot, const double* data);
struct Assets {
    std::vector<double> emojis;
    std::vector<sk_sp<SkImage>> images;
    std::array<double, 2> symbols{};
    std::vector<double> symbolLayers;
    std::vector<std::shared_ptr<const peach_text::TextSymbolVector>> symbolVectors;
};
struct Plan {
    peach_text::ParagraphInputs inputs;
    peach_text::BuiltParagraph built;
    peach_text_draw::Numeric numeric;
    double width = 0, height = 0;
    std::array<double, 15> geometry{};
    std::vector<double> emojis, symbols, runs, markers;
    std::array<double, 10> decoration{};
    int overlayFlags = 0;
    uintptr_t markerParagraph = 0;
    std::string markerKey;
    std::unordered_set<std::string> requestedMarkers;
    uintptr_t pointer() const;
    double paragraphHeight() const;
    bool prepare(int slot, double dpr, double width);
    bool resolveAssets(int slot, double dpr, Assets& out) const;
    SkMatrix overlayMatrix(const SkMatrix& source, const double* geometry, double x, double y, bool snapshot) const;
    void prepareNumeric(int slot,double fontGeneration,double now);
    void receipt(uint64_t node,const double* placed,int flags,double x,double y,double dpr,double fontGeneration,bool clips) const;
};
}
