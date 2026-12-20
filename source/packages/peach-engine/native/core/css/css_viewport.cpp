#include "css_viewport.h"

#ifndef PEACH_NO_CSS_CASCADE

#include "../style/cascade/computed_style.h"
#include "css_host.h"
#include "../style/gradient_style.h"
#include "../style/style_entries.h"
#include "../../scene_table.h"
#include "../style/peach_core_closure_fields.h"

#include <algorithm>

namespace peach_core_impl {
namespace {
using namespace peach::css;

constexpr uint32_t overflowFields[]{PEACH_FIELD_overflow, PEACH_FIELD_overflowX, PEACH_FIELD_overflowY};
constexpr uint32_t backgroundFields[]{
  PEACH_FIELD_backgroundColor, PEACH_FIELD_experimental_backgroundImage,
  PEACH_FIELD_experimental_backgroundSize, PEACH_FIELD_experimental_backgroundPosition,
  PEACH_FIELD_experimental_backgroundRepeat, PEACH_FIELD_backgroundOrigin,
  PEACH_FIELD_backgroundClip, PEACH_FIELD_backgroundAttachment,
  PEACH_FIELD_backgroundBlendMode,
};

const peach_style_entry* box(const ComputedStyle& style, uint32_t field) {
  return style.entry(StyleGroup::Box, field);
}

bool visible(const ComputedStyle& style, bool body) {
  const auto* display = box(style, PEACH_FIELD_display);
  return !display || (display->value[0] != PEACH_ENUM_display_none &&
                     (!body || display->value[0] != PEACH_ENUM_display_contents));
}

bool paintsImage(const ComputedStyle& style) {
  const auto* image = style.entry(StyleGroup::Paint, PEACH_FIELD_experimental_backgroundImage);
  return image && image->value[0] > 0;
}

bool paintsBackground(const ComputedStyle& style) {
  const auto* color = style.entry(StyleGroup::Paint, PEACH_FIELD_backgroundColor);
  return paintsImage(style) || (color && color->value[3] > 0);
}

Records backgroundEntries(const ComputedStyle* style, bool canvas) {
  Records result;
  for (const uint32_t field : backgroundFields) {
    const auto* entry = style && !(canvas && field == PEACH_FIELD_backgroundClip)
        ? style->entry(StyleGroup::Paint, field) : nullptr;
    if (entry) {
      const auto entries = std::span(style->group(StyleGroup::Paint).entries);
      const size_t count = peach_style_store::styleSpan(entry, entries.data() + entries.size() - entry);
      if (count > 0) result.insert(result.end(), entry, entry + count);
      else result.push_back({field, PEACH_STYLE_UNSET, {}});
    } else {
      result.push_back({field, PEACH_STYLE_UNSET, {}});
    }
  }
  if (canvas) {
    constexpr auto field = PEACH_FIELD_imageRendering;
    const auto* sampling = style ? style->entry(StyleGroup::Inherited, field) : nullptr;
    result.push_back(sampling ? *sampling : peach_style_entry{field, PEACH_STYLE_UNSET, {}});
  }
  return result;
}

std::array<peach_style_entry, 3> overflowEntries(const ComputedStyle* style, bool viewport) {
  std::array<peach_style_entry, 3> entries{};
  for (size_t index = 0; index < entries.size(); ++index) {
    const auto field = overflowFields[index];
    const auto* old = style ? box(*style, field) : nullptr;
    entries[index] = old ? *old : peach_style_entry{field, PEACH_STYLE_UNSET, {}};
    if (!viewport) continue;
    entries[index].unit = PEACH_STYLE_NUMBER;
    auto& mode = entries[index].value[0];
    if (!old || mode == PEACH_ENUM_overflow_visible) mode = PEACH_ENUM_overflow_auto;
    else if (mode == PEACH_ENUM_overflow_clip) mode = PEACH_ENUM_overflow_hidden;
  }
  if (viewport) {
    const auto has = [&](int mode) { return entries[1].value[0] == mode || entries[2].value[0] == mode; };
    entries[0].value[0] = has(PEACH_ENUM_overflow_scroll) ? PEACH_ENUM_overflow_scroll :
        has(PEACH_ENUM_overflow_auto) ? PEACH_ENUM_overflow_auto : PEACH_ENUM_overflow_hidden;
  }
  return entries;
}
}  // namespace

void CssViewport::update(CssHost& host, const StyleDocument& document, int viewport,
                         const Element* html, bool& layout, bool& transform) {
  if (!html && !html_) return;
  const Element* body = nullptr;
  if (html && html->computed) {
    size_t steps = 0;
    for (auto* child = document.elementAt(html->first); child && steps < 65536;
         child = document.elementAt(child->next), ++steps) {
      if (document.atoms().text(child->tag) != "body") continue;
      body = child;
      break;
    }
  }
  const Node htmlNode = html ? html->node : Node{}, bodyNode = body ? body->node : Node{};
  auto root = html ? html->computed : nullptr, content = body ? body->computed : nullptr;
  if (viewport_ == viewport && html_ == htmlNode && body_ == bodyNode &&
      htmlStyle_ == root && bodyStyle_ == content) return;
  const int previousDocument = documentSlot();
  viewport_ = viewport;
  html_ = htmlNode;
  body_ = bodyNode;
  htmlStyle_ = root;
  bodyStyle_ = content;
  if (documentSlot() != previousDocument) host.positionProjectionChanged();

  const auto apply = [&](int slot, std::span<const peach_style_entry> entries) {
    host.apply(slot, entries, layout, transform);
  };
  Node background, overflow;
  const ComputedStyle* canvas = nullptr;
  const ComputedStyle* scroll = nullptr;
  const bool documentVisible = root && visible(*root, false);
  if (documentVisible) {
    const bool eligibleBody = content && visible(*content, true) && !content->containsDocumentPaint;
    if (paintsBackground(*root)) {
      background = htmlNode;
      canvas = root.get();
    } else if (eligibleBody && !root->containsDocumentPaint && paintsBackground(*content)) {
      const auto* paint = content->paint.get();
      const bool clipsText = paint && std::ranges::any_of(paint->background[ComputedPaint::Clip], [](const auto& clip) {
        return clip == "text" || clip == "border-area text";
      });
      if (!clipsText) {
        background = bodyNode;
        canvas = content.get();
      }
    }
    const auto* rootOverflow = box(*root, PEACH_FIELD_overflow);
    const bool fromBody = eligibleBody && !root->containsDocumentPaint &&
        (!rootOverflow || rootOverflow->value[0] == PEACH_ENUM_overflow_visible);
    scroll = fromBody ? content.get() : root.get();
    if (box(*scroll, PEACH_FIELD_overflow)) overflow = fromBody ? bodyNode : htmlNode;
  }
  if (background_ != background) {
    if (const auto* previous = document.element(background_))
      apply(previous->node.slot, backgroundEntries(previous->computed.get(), false));
    background_ = background;
  }
  if (overflow_ != overflow) {
    if (const auto* previous = document.element(overflow_))
      apply(previous->node.slot, overflowEntries(previous->computed.get(), false));
    overflow_ = overflow;
  }
  if (background) apply(background.slot, backgroundEntries(nullptr, false));
  if (overflow) apply(overflow.slot, overflowEntries(nullptr, false));
  if (viewport >= 0) {
    apply(viewport, backgroundEntries(canvas, true));
    apply(viewport, overflowEntries(scroll, documentVisible));
  }
  hasImage_ = canvas && paintsImage(*canvas);
  positionBackground(host);
}

void CssViewport::positionBackground(CssHost& host) const {
  if (viewport_ < 0) return;
  std::optional<peach_style_store::BackgroundCanvas> area;
  if (hasImage_ && html_.slot >= 0) {
    using namespace peach_scene;
    const auto* bounds = host.doubles(html_.slot);
    area.emplace();
    area->x = bounds[kX];
    area->y = bounds[kY];
    area->width = bounds[kWidth];
    area->height = bounds[kHeight];
    host.contentInsets(html_.slot, area->content.data(), area->border.data());
  }
  host.setBackgroundCanvas(viewport_, area);
}

}  // namespace peach_core_impl

#endif
