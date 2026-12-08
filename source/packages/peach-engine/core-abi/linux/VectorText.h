#pragma once

#include "../vector/glyph-outline.h"
#include <gtk/gtk.h>
#include <pango/pangocairo.h>
#include <cmath>
#include <limits>

namespace peach::linux_host {
inline void shapeVectorText(GtkWidget* widget, const peach_vector::VectorText& text,
                            peach_vector::GlyphOutline& output) {
  auto* context = widget ? PANGO_CONTEXT(g_object_ref(gtk_widget_get_pango_context(widget)))
                         : pango_font_map_create_context(pango_cairo_font_map_get_default());
  auto* layout = pango_layout_new(context);
  auto* font = pango_font_description_copy(pango_context_get_font_description(context));
  if (!text.family.empty()) pango_font_description_set_family(font, text.family.c_str());
  pango_font_description_set_absolute_size(font, text.size * PANGO_SCALE);
  pango_font_description_set_weight(font, static_cast<PangoWeight>(text.weight));
  pango_font_description_set_style(font, text.italic ? PANGO_STYLE_ITALIC : PANGO_STYLE_NORMAL);
  pango_layout_set_font_description(layout, font);
  pango_font_description_free(font);
  pango_layout_set_single_paragraph_mode(layout, true);
  pango_layout_set_text(layout, text.text.data(), static_cast<int>(text.text.size()));
  if (text.spacing != 0) {
    auto* attrs = pango_attr_list_new();
    const double units = std::clamp(std::round(text.spacing * PANGO_SCALE),
        double(std::numeric_limits<int>::min()), double(std::numeric_limits<int>::max()));
    pango_attr_list_insert(attrs, pango_attr_letter_spacing_new(int(units)));
    pango_layout_set_attributes(layout, attrs);
    pango_attr_list_unref(attrs);
  }
  int width;
  pango_layout_get_size(layout, &width, nullptr);
  const double x = text.x - text.anchor * width / PANGO_SCALE;
  const double y = text.y - double(pango_layout_get_baseline(layout)) / PANGO_SCALE;
  auto* surface = cairo_recording_surface_create(CAIRO_CONTENT_ALPHA, nullptr);
  auto* cr = cairo_create(surface);
  cairo_move_to(cr, x, y);
  pango_cairo_layout_path(cr, layout);
  auto* path = cairo_copy_path(cr);
  double moveX = 0, moveY = 0;
  bool moved = false;
  for (int i = 0; i < path->num_data;) {
    const auto* p = path->data + i;
    i += p->header.length;
    if (p->header.type == CAIRO_PATH_MOVE_TO) {
      moveX = p[1].point.x;
      moveY = p[1].point.y;
      moved = true;
      continue;
    }
    if (moved) { output.move(moveX, moveY); moved = false; }
    switch (p->header.type) {
      case CAIRO_PATH_LINE_TO: output.line(p[1].point.x, p[1].point.y); break;
      case CAIRO_PATH_CURVE_TO: output.cubic(p[1].point.x, p[1].point.y, p[2].point.x,
          p[2].point.y, p[3].point.x, p[3].point.y); break;
      case CAIRO_PATH_CLOSE_PATH: output.close(); break;
      default: break;
    }
  }
  cairo_path_destroy(path);
  cairo_destroy(cr);
  cairo_surface_destroy(surface);
  g_object_unref(layout);
  g_object_unref(context);
}
}
