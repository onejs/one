// the zoom transition a native frame draws without javascript: the source
// snapshot riding the card, and the opaque backdrop the card dissolves over.
// the snapshot paint publishes an overlay for its transition program.
// every number that moves is a field of the
// transition program, which the animation step samples at the same time as the
// lanes it writes, so a tick draws exactly the programme sample the card's
// lanes show. frame.cpp draws the snapshot after the surface walk and
// walk.cpp the backdrop under the card's opacity layer.
#pragma once

#include <algorithm>
#include <array>
#include <cstdint>
#include <optional>
#include <vector>

#include "include/core/SkImage.h"
#include "include/core/SkRect.h"
#include "include/core/SkRefCnt.h"

extern "C" uintptr_t peach_anim_program_values(int id);
extern "C" double peach_anim_program_serial(int id);

namespace peach_zoom {

constexpr int kQuad = 4;

// one number of the zoom state: the program's sample at `index`, or zero for a
// number the state leaves out
struct Field {
    int index = -1;
};

struct Quad {
    Field at[kQuad];
};

struct Overlay {
    // the surface's root slot, which stays put across frame arms
    int root = -1;
    int program = -1;
    double serial = 0;
    // the card wrapper's slot, which paintBox draws the backdrop under
    int wrapper = -1;
    // zoomClip.rect as x, y, width, height, and its corners as tl, tr, br, bl
    Quad rect;
    Quad radii;
    Field sourceOpacity;
    Field insetX;
    Field insetY;
    Field cardOpacity;
    // the card's own corners and the inner clip's, which the backdrop takes the
    // larger of
    Quad outer;
    Quad inner;
    Quad snapshot;
    // the clipping views above the card's stack, nearest first
    std::vector<int> ancestors;
    // the screen's background the card dissolves over
    float color[kQuad] = {};
    sk_sp<SkImage> image;
    std::optional<std::array<double, 24>> stackSample;
    // the bounds the last draw covered, which the next frame repaints
    SkRect drawn = SkRect::MakeEmpty();

    template<class Index>
    void bindFields(Index index) {
        const auto field = [&](Field& value) { value.index = index(); };
        const auto quad = [&](Quad& values) { for (auto& value : values.at) field(value); };
        quad(rect);
        quad(radii);
        field(sourceOpacity);
        field(insetX);
        field(insetY);
        field(cardOpacity);
        quad(outer);
        quad(inner);
        quad(snapshot);
    }
};

inline std::vector<Overlay> overlays;

inline void clearOverlay(int root, int wrapper) {
    std::erase_if(overlays, [&](const Overlay& overlay) {
        return overlay.root == root && overlay.wrapper == wrapper;
    });
}

inline bool hasOverlay(int program) {
    const double serial = peach_anim_program_serial(program);
    return serial && std::any_of(overlays.begin(), overlays.end(), [&](const Overlay& overlay) {
        return overlay.program == program && overlay.serial == serial;
    });
}

inline void clearProgramOverlay(int program) {
    const double serial = peach_anim_program_serial(program);
    std::erase_if(overlays, [&](const Overlay& overlay) {
        return overlay.program == program && overlay.serial == serial;
    });
}

// set while a native frame walks a surface: javascript's own paint draws the
// backdrop itself, so only a native walk asks the overlay for it
inline bool nativeFrame = false;

inline double read(const double* values, const Field& field) {
    return field.index < 0 ? 0 : values[field.index];
}

// the overlay's values this frame, or null when its program is gone
inline const double* values(const Overlay& overlay) {
    if (overlay.stackSample) return overlay.stackSample->data();
    if (peach_anim_program_serial(overlay.program) != overlay.serial) return nullptr;
    return reinterpret_cast<const double*>(peach_anim_program_values(overlay.program));
}

struct Backdrop {
    float color[kQuad];
    double width;
    double height;
    double radii[kQuad];
};

// the backdrop a card wrapper dissolves over, while its opacity is below one.
// paintBox asks for every box, so an idle table costs one size test
inline bool backdropFor(int slot, double wrapperWidth, double wrapperHeight, Backdrop& out) {
    if (!nativeFrame || overlays.empty()) return false;
    for (const Overlay& overlay : overlays) {
        if (overlay.wrapper != slot) continue;
        const double* sample = values(overlay);
        if (!sample || read(sample, overlay.cardOpacity) >= 1) return false;
        for (int corner = 0; corner < kQuad; corner++) {
            out.color[corner] = overlay.color[corner];
            const double outer = read(sample, overlay.outer.at[corner]);
            const double inner = read(sample, overlay.inner.at[corner]);
            out.radii[corner] = outer > inner ? outer : inner;
        }
        out.width = wrapperWidth - read(sample, overlay.insetX);
        out.height = wrapperHeight - read(sample, overlay.insetY);
        return true;
    }
    return false;
}

}  // namespace peach_zoom
