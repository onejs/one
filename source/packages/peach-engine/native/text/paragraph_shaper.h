#pragma once

#include "../core/peach_core_text.h"
#include "include/core/SkPicture.h"
#include <memory>

namespace skia::textlayout { class Paragraph; }

namespace peach_text {

// the content box is in local points, with padding and border resolved.
// the returned recording owns its ink and can outlive the attributed record.
using ShapeAndPlaceParagraph = sk_sp<SkPicture>(peach_core*, const peach_text_record&,
    const peach_rect& content, std::unique_ptr<skia::textlayout::Paragraph>* shaped, SkPoint* origin);

}  // namespace peach_text
