#pragma once

#include <cstdint>

class SkCanvas;

// a text's strokes past its paragraph, at the paragraph origin: the solid
// decorations coretext and textkit place, the dashed and double ones, and the
// code span backgrounds. peach_scene_text operation 12 hands one record: the
// canvas, paragraph, attributed, raster scale, overlay snap bias, paint
// origin y, dpr, the block font's line height, then the runs and their count
namespace peach_text_decoration {

enum Kind { kNone, kSwiftUISolid, kTextKitUnderline, kDashed, kDouble };
enum Line { kUnderline = 1, kStrike = 2 };
// a run's lanes: its utf16 range, decoration kind, lines, stroke colour and
// scaled font size, then whether a code background fills it, that colour,
// whether a border strokes it and that colour
enum RunLane {
    kStart, kEnd, kKind, kLine, kColor, kFontSize = kColor + 4, kCode, kBackground,
    kBorder = kBackground + 4, kBorderColor, kRunLanes = kBorderColor + 4,
};

struct Overlay {
    SkCanvas* canvas;
    uintptr_t paragraph;
    bool attributed;
    double rasterScale, snapBias, origin, dpr, referenceHeight;
    const double* runs;
    int count;
};

void draw(const double* data);

}  // namespace peach_text_decoration
