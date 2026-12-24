#include "text_draw.h"
#include "numeric_text.h"
#include "../pointer_lane.h"
#include "../text/attributed_paragraph.h"
#include "include/core/SkPictureRecorder.h"
#include "modules/skparagraph/include/Paragraph.h"
#include <algorithm>
#include <cmath>

namespace peach_text_draw {
void Numeric::set(double* data) {
    if (!data) { enabled = false; text.clear(); key.clear(); return; }
    enabled = data[0] != 0;
    if (!enabled) { text.clear(); key.clear(); return; }
    const auto* textPtr = peach::lanePointer<char16_t>(data[1]);
    const size_t textLen = std::isfinite(data[2]) && data[2] > 0 ? static_cast<size_t>(data[2]) : 0;
    if (textPtr && textLen) text.assign(textPtr, textLen);
    else text.clear();
    const auto* keyPtr = peach::lanePointer<char16_t>(data[3]);
    const size_t keyLen = std::isfinite(data[4]) && data[4] > 0 ? static_cast<size_t>(data[4]) : 0;
    if (keyPtr && keyLen) key.assign(keyPtr, keyLen);
    else key.clear();
    fontSize = data[5]; speed = data[6]; delay = data[7]; direction = data[8]; now = data[9];
    clockRevision = peach_numeric_text::clockRevision();
}

bool Numeric::draw(uint64_t node, SkCanvas* canvas, uintptr_t paragraph, bool attributed,
                   const sk_sp<SkPicture>& overlay, double x, double y, double offsetX,
                   double offsetY, double height, double dpr) const {
    if (!enabled || !canvas || !paragraph) return false;
    double data[14] = {double(reinterpret_cast<uintptr_t>(text.data())), double(text.size()),
            double(reinterpret_cast<uintptr_t>(key.data())), double(key.size())};
    sk_sp<SkPicture> snapshot;
    if (peach_numeric_text::operation(node, 7, data)) {
        SkPictureRecorder recorder;
        auto* recording = recorder.beginRecording(SkRect::MakeLTRB(-1e6, -1e6, 1e6, 1e6));
        if (attributed)
            reinterpret_cast<peach_text::AttributedParagraph*>(paragraph)->draw(recording, offsetX, offsetY, dpr);
        else
            reinterpret_cast<skia::textlayout::Paragraph*>(paragraph)->paint(recording, offsetX, offsetY, dpr);
        if (overlay) {
            recording->translate(offsetX, offsetY);
            recording->drawPicture(overlay);
        }
        snapshot = recorder.finishRecordingAsPicture();
    }
    const double draw[14] = {double(reinterpret_cast<uintptr_t>(canvas)), x, y,
            clockRevision == peach_numeric_text::clockRevision() ? now : peach_numeric_text::time(),
            double(reinterpret_cast<uintptr_t>(snapshot.get())),
            double(paragraph), attributed ? 1.0 : 0.0, offsetX, offsetY, height, fontSize,
            speed, delay, direction};
    std::copy_n(draw, 14, data);
    return peach_numeric_text::operation(node, 8, data) != 0;
}
}
