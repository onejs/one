#include "Controls.h"
#include "../mount/PeachMeasurement.h"
#include "../text/desktop_fonts.h"
#include "../peach_core_css.h"
#include "../closure/inline-text.h"
#include "include/core/SkData.h"
#include "include/core/SkStream.h"
#include "include/core/SkString.h"
#include "include/core/SkTypeface.h"

#include <algorithm>
#include <cmath>
#include <vte/vte.h>
#include <webkit/webkit.h>
#include <cstdio>
#include <dlfcn.h>
#include <fontconfig/fontconfig.h>
#include <pango/pangofc-fontmap.h>
#include <sys/mman.h>
#include <unistd.h>
#include <unordered_map>
#include <utility>

namespace peach::linux_host {
namespace {

#define PEACH_WEBKIT_API(F) \
  F(webkit_web_view_new) \
  F(webkit_web_view_get_type) \
  F(webkit_web_view_get_user_content_manager) \
  F(webkit_web_view_get_settings) \
  F(webkit_settings_set_hardware_acceleration_policy) \
  F(webkit_web_view_set_background_color) \
  F(webkit_user_content_manager_register_script_message_handler) \
  F(webkit_user_script_new_for_world) \
  F(webkit_user_content_manager_add_script) \
  F(webkit_user_script_unref) \
  F(webkit_web_view_load_html) \
  F(webkit_web_view_load_uri) \
  F(webkit_user_script_new) \
  F(webkit_user_content_manager_remove_all_scripts) \
  F(webkit_web_view_get_uri) \
  F(webkit_web_view_get_title) \
  F(webkit_web_view_can_go_back) \
  F(webkit_web_view_can_go_forward) \
  F(webkit_web_view_go_back) \
  F(webkit_web_view_go_forward) \
  F(webkit_web_view_reload) \
  F(webkit_web_view_evaluate_javascript) \
  F(webkit_web_view_get_main_resource) \
  F(webkit_web_resource_get_response) \
  F(webkit_uri_response_get_status_code) \
  F(jsc_value_to_string)

struct WebKit {
#define WEBKIT_MEMBER(name) decltype(&::name) name;
  PEACH_WEBKIT_API(WEBKIT_MEMBER)
#undef WEBKIT_MEMBER
};

const WebKit* webKit() {
  static const auto loaded = []() -> std::unique_ptr<WebKit> {
    auto* module = dlopen("libwebkitgtk-6.0.so.4", RTLD_NOW | RTLD_LOCAL);
    if (!module) {
      std::fprintf(stderr, "GTK iframe: %s\n", dlerror());
      return {};
    }
    auto api = std::make_unique<WebKit>();
#define WEBKIT_LOAD(name) \
    api->name = reinterpret_cast<decltype(api->name)>(dlsym(module, #name)); \
    if (!api->name) { \
      std::fprintf(stderr, "GTK iframe: missing %s\n", #name); \
      dlclose(module); \
      return {}; \
    }
    PEACH_WEBKIT_API(WEBKIT_LOAD)
#undef WEBKIT_LOAD
    return api;
  }();
  return loaded.get();
}
#undef PEACH_WEBKIT_API

std::string json(std::string_view text) {
  std::string out = "\"";
  for (const unsigned char c : text) {
    if (c == '"' || c == '\\') out += {'\\', char(c)};
    else if (c < 0x20) {
      char escape[7];
      std::snprintf(escape, sizeof escape, "\\u%04x", c);
      out += escape;
    } else out += char(c);
  }
  return out + "\"";
}

constexpr const char* webViewBridge =
    "window.oneWebView = { postMessage: data =>"
    " window.webkit.messageHandlers.oneWebView.postMessage(String(data)) };";

int utf16Offset(const std::string& text, int characters) {
  int units = 0;
  for (const char* ch = text.c_str(); *ch && characters > 0; ch = g_utf8_next_char(ch), --characters)
    units += g_utf8_get_char(ch) > 0xffff ? 2 : 1;
  return units;
}

std::string_view utf16Prefix(std::string_view text, int units) {
  for (auto* ch = text.data(); ch < text.data() + text.size(); ch = g_utf8_next_char(ch)) {
    units -= g_utf8_get_char(ch) > 0xffff ? 2 : 1;
    if (units < 0) return text.substr(0, ch - text.data());
  }
  return text;
}

int characterOffset(const std::string& text, int units) {
  int characters = 0;
  for (const char* ch = text.c_str(); *ch && units > 0; ch = g_utf8_next_char(ch), ++characters)
    units -= g_utf8_get_char(ch) > 0xffff ? 2 : 1;
  return characters;
}

// clips a control to what shows of it, and leaves out what the page draws over it
struct ControlClip {
  GtkWidget parent;
  GdkRectangle viewport;
  const std::vector<ControlCover>* covers;
};
struct ControlClipClass { GtkWidgetClass parent; };

G_DEFINE_TYPE(ControlClip, control_clip, GTK_TYPE_WIDGET)

void control_clip_init(ControlClip*) {}

void snapshotCover(GtkSnapshot* snapshot, const ControlCover& cover) {
  GskRoundedRect shape;
  graphene_size_t corners[4];
  for (int corner = 0; corner < 4; ++corner)
    corners[corner] = GRAPHENE_SIZE_INIT(float(cover.radii[corner]), float(cover.radii[corner]));
  const graphene_rect_t bounds = GRAPHENE_RECT_INIT(float(cover.rect.x), float(cover.rect.y),
      float(cover.rect.width), float(cover.rect.height));
  gsk_rounded_rect_init(&shape, &bounds, &corners[0], &corners[1], &corners[2], &corners[3]);
  const GdkRGBA color{cover.color[0], cover.color[1], cover.color[2], cover.color[3]};
  gtk_snapshot_push_rounded_clip(snapshot, &shape);
  gtk_snapshot_append_color(snapshot, &color, &bounds);
  gtk_snapshot_pop(snapshot);
}

void control_clip_class_init(ControlClipClass* klass) {
  G_OBJECT_CLASS(klass)->dispose = [](GObject* object) {
    if (auto* child = gtk_widget_get_first_child(GTK_WIDGET(object))) gtk_widget_unparent(child);
    G_OBJECT_CLASS(control_clip_parent_class)->dispose(object);
  };
  GTK_WIDGET_CLASS(klass)->size_allocate = [](GtkWidget* widget, int, int, int) {
    auto* control = gtk_widget_get_first_child(widget);
    const auto& box = reinterpret_cast<ControlClip*>(widget)->viewport;
    if (!box.width || !box.height) return;
    // an entry learns its font's ascent, and so where its text stands, only when measured
    gtk_widget_measure(control, GTK_ORIENTATION_VERTICAL, box.width, nullptr, nullptr, nullptr, nullptr);
    gtk_widget_size_allocate(control, &box, -1);
  };
  GTK_WIDGET_CLASS(klass)->snapshot = [](GtkWidget* widget, GtkSnapshot* snapshot) {
    const auto& covers = *reinterpret_cast<ControlClip*>(widget)->covers;
    auto* control = gtk_widget_get_first_child(widget);
    for (const auto& cover : covers) {
      if (cover.tints) continue;
      gtk_snapshot_push_mask(snapshot, GSK_MASK_MODE_INVERTED_ALPHA);
      snapshotCover(snapshot, cover);
      gtk_snapshot_pop(snapshot);
    }
    gtk_widget_snapshot_child(widget, control, snapshot);
    for (const auto& cover : covers) {
      if (!cover.tints) continue;
      gtk_snapshot_push_mask(snapshot, GSK_MASK_MODE_ALPHA);
      gtk_widget_snapshot_child(widget, control, snapshot);
      gtk_snapshot_pop(snapshot);
      snapshotCover(snapshot, cover);
      gtk_snapshot_pop(snapshot);
    }
    for (const auto& cover : covers)
      if (!cover.tints) gtk_snapshot_pop(snapshot);
  };
}

struct Slot {
  void mount(GtkFixed* layer, GtkWidget* widget) {
    clip = static_cast<ControlClip*>(g_object_new(control_clip_get_type(), nullptr));
    clip->covers = &covers;
    targetable = gtk_widget_get_can_target(widget);
    gtk_widget_set_overflow(GTK_WIDGET(clip), GTK_OVERFLOW_HIDDEN);
    gtk_widget_set_can_target(GTK_WIDGET(clip), targetable);
    gtk_widget_set_parent(widget, GTK_WIDGET(clip));
    gtk_fixed_put(layer, GTK_WIDGET(clip), 0, 0);
    gtk_widget_set_child_visible(GTK_WIDGET(clip), FALSE);
  }

  ~Slot() {
    gtk_fixed_remove(GTK_FIXED(gtk_widget_get_parent(GTK_WIDGET(clip))), GTK_WIDGET(clip));
  }

  void place(const peach_core_scene::ControlPlacement& next) {
    if (placement == next) return;
    placement = next;
    auto* widget = GTK_WIDGET(clip);
    gtk_widget_set_child_visible(widget, next.opacity > 0);
    if (!next.opacity) return;
    const auto& frame = next.frame;
    const auto& visible = next.clip;
    const GdkRectangle rect{int(std::lround(frame.x - visible.x)),
        int(std::lround(frame.y - visible.y)), int(std::lround(frame.width)),
        int(std::lround(frame.height))};
    if (!gdk_rectangle_equal(&clip->viewport, &rect)) {
      clip->viewport = rect;
      gtk_widget_queue_allocate(widget);
    }
    gtk_widget_set_opacity(widget, next.opacity);
    gtk_widget_set_size_request(widget, std::lround(visible.width), std::lround(visible.height));
    gtk_fixed_move(GTK_FIXED(gtk_widget_get_parent(widget)), widget, visible.x, visible.y);
  }

  // each cover arrives in surface coordinates and is kept in the clip's own
  void cover(std::vector<ControlCover> next) {
    const auto& box = placement.clip;
    bool open = true;
    for (auto& cover : next) {
      cover.rect.x -= box.x;
      cover.rect.y -= box.y;
      const double x = box.width / 2 - cover.rect.x, y = box.height / 2 - cover.rect.y;
      if (x >= 0 && y >= 0 && x < cover.rect.width && y < cover.rect.height) open = false;
    }
    // resizing can move the control's center past an unchanged cover.
    gtk_widget_set_can_target(GTK_WIDGET(clip), targetable && open);
    if (next == covers) return;
    covers = std::move(next);
    gtk_widget_queue_draw(GTK_WIDGET(clip));
  }

  ControlClip* clip;
  std::vector<ControlCover> covers;
  bool targetable = true;
  peach_core_scene::ControlPlacement placement;
};

struct TerminalWidget {
  VteTerminal parent;
  void (*resized)(TerminalWidget*);
  void* user;
};
struct TerminalWidgetClass { VteTerminalClass parent; };

G_DEFINE_TYPE(TerminalWidget, terminal_widget, VTE_TYPE_TERMINAL)

void terminal_widget_init(TerminalWidget*) {}

void terminal_widget_class_init(TerminalWidgetClass* klass) {
  GTK_WIDGET_CLASS(klass)->size_allocate = [](GtkWidget* widget, int width, int height, int baseline) {
    GTK_WIDGET_CLASS(terminal_widget_parent_class)->size_allocate(widget, width, height, baseline);
    auto* terminal = reinterpret_cast<TerminalWidget*>(widget);
    if (terminal->resized) terminal->resized(terminal);
  };
}

std::string cssColor(const peach::desktop::FieldColor& color) {
  const GdkRGBA rgba{float(color.r), float(color.g), float(color.b), float(color.a)};
  auto* text = gdk_rgba_to_string(&rgba);
  std::string result(text);
  g_free(text);
  return result;
}

// GTK finds fonts by name through fontconfig, so a face the page brings goes there first
const std::string& pageFamily(SkTypeface& face) {
  static std::unordered_map<SkTypefaceID, std::string> families;
  const auto [entry, added] = families.try_emplace(face.uniqueID());
  if (!added) return entry->second;
  SkString name;
  face.getFamilyName(&name);
  entry->second = name.c_str();
  int index = 0;
  const auto stream = face.openStream(&index);
  const auto data = stream ? SkData::MakeFromStream(stream.get(), stream->getLength()) : nullptr;
  // fontconfig takes a path and opens it for as long as the app runs, so this stays open
  const int file = data ? memfd_create("one-font", MFD_CLOEXEC) : -1;
  if (file < 0 || write(file, data->data(), data->size()) != ssize_t(data->size())) return entry->second;
  const auto path = "/proc/self/fd/" + std::to_string(file);
  if (FcConfigAppFontAddFile(nullptr, reinterpret_cast<const FcChar8*>(path.c_str())))
    pango_fc_font_map_config_changed(PANGO_FC_FONT_MAP(pango_cairo_font_map_get_default()));
  return entry->second;
}

// the page's text style as gtk css
std::string textCss(peach_core* core, GtkWidget* canvas, const peach::desktop::FieldStyle& style) {
  std::string css;
  const auto families = peach::css::fontFamilyNames(style.family);
  if (!families.empty()) {
    const auto* font = pango_context_get_font_description(gtk_widget_get_pango_context(canvas));
    const auto fonts = peach::desktop::linuxFonts(pango_font_description_get_family(font));
    const auto pageFonts = peach_core_impl::painterAppFonts(core);
    for (const auto& family : families) {
      css += css.empty() ? "font-family:\"" : ",\"";
      const auto page = pageFonts ? pageFonts->matchFamilyStyle(family.name.c_str(), SkFontStyle(
          style.weight > 0 ? style.weight : 400, SkFontStyle::kNormal_Width,
          style.italic ? SkFontStyle::kItalic_Slant : SkFontStyle::kUpright_Slant)) : nullptr;
      for (auto c : page ? std::string_view(pageFamily(*page)) : fonts.resolve(family)) {
        if (c == '"' || c == '\\') css += '\\';
        css += c == '\n' || c == '\r' || c == '\f' ? ' ' : c;
      }
      css += '"';
    }
    css += ';';
  }
  if (style.size && std::isfinite(*style.size) && *style.size >= 0)
    css += "font-size:" + std::to_string(*style.size) + "px;";
  if (style.weight > 0 && style.weight <= 1000)
    css += "font-weight:" + std::to_string(style.weight) + ";";
  if (style.italic) css += "font-style:italic;";
  if (style.letterSpacing != 0) css += "letter-spacing:" + std::to_string(style.letterSpacing) + "px;";
  if (style.color) css += "color:" + cssColor(*style.color) + ";";
  if (style.caret) css += "caret-color:" + cssColor(*style.caret) + ";";
  return css;
}

}  // namespace

struct Controls::Field : Slot {
  Field(Controls& owner, peach_node node, bool multiline) : owner(owner), node(node) {
    if (multiline) {
      control = gtk_text_view_new();
      buffer = gtk_text_view_get_buffer(GTK_TEXT_VIEW(control));
      gtk_text_view_set_wrap_mode(GTK_TEXT_VIEW(control), GTK_WRAP_WORD_CHAR);
      auto* scroll = gtk_scrolled_window_new();
      gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(scroll), GTK_POLICY_NEVER, GTK_POLICY_AUTOMATIC);
      gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(scroll), control);
      widget = gtk_overlay_new();
      gtk_overlay_set_child(GTK_OVERLAY(widget), scroll);
      placeholder = gtk_label_new("");
      gtk_widget_add_css_class(placeholder, "dim-label");
      gtk_widget_set_valign(placeholder, GTK_ALIGN_START);
      gtk_widget_set_can_target(placeholder, FALSE);
      gtk_accessible_update_state(GTK_ACCESSIBLE(placeholder), GTK_ACCESSIBLE_STATE_HIDDEN, TRUE, -1);
      gtk_overlay_add_overlay(GTK_OVERLAY(widget), placeholder);
      g_signal_connect(buffer, "changed", G_CALLBACK(+[](GtkTextBuffer*, Field* self) {
        self->changed();
      }), this);
      g_signal_connect(buffer, "mark-set", G_CALLBACK(+[](GtkTextBuffer* buffer, GtkTextIter*,
          GtkTextMark* mark, Field* self) {
        if (mark == gtk_text_buffer_get_insert(buffer) || mark == gtk_text_buffer_get_selection_bound(buffer))
          self->selectionChanged();
      }), this);
      g_signal_connect(buffer, "insert-text", G_CALLBACK(+[](GtkTextBuffer* buffer, GtkTextIter* at,
          const char* value, int length, Field* self) {
        if (self->updating) return;
        if (length == 1 && value[0] == '\n' && self->submitBehavior != "newline") {
          g_signal_stop_emission_by_name(buffer, "insert-text");
          self->submit();
          return;
        }
        self->limitInsertion(buffer, value, length, [&](int bytes) {
          gtk_text_buffer_insert(buffer, at, value, bytes);
        });
      }), this);
    } else {
      widget = control = gtk_entry_new();
      g_signal_connect(control, "changed", G_CALLBACK(+[](GtkEditable*, Field* self) {
        self->changed();
      }), this);
      for (const auto* property : {"notify::cursor-position", "notify::selection-bound"})
        g_signal_connect(control, property, G_CALLBACK(+[](GObject*, GParamSpec*, Field* self) {
          self->selectionChanged();
        }), this);
      g_signal_connect(control, "activate", G_CALLBACK(+[](GtkEntry*, Field* self) {
        self->submit();
      }), this);
    }

    preeditOwner = multiline ? G_OBJECT(control) : G_OBJECT(gtk_editable_get_delegate(GTK_EDITABLE(control)));
    if (!multiline) {
      g_signal_connect(preeditOwner, "insert-text", G_CALLBACK(+[](GtkEditable* entry,
          const char* value, int length, int* position, Field* self) {
        self->limitInsertion(entry, value, length, [&](int bytes) {
          gtk_editable_insert_text(entry, value, bytes, position);
        });
      }), this);
    }
    textStyle = gtk_css_provider_new();
    for (auto* styled : {control, multiline ? placeholder : GTK_WIDGET(preeditOwner)})
      gtk_style_context_add_provider(gtk_widget_get_style_context(styled),
          GTK_STYLE_PROVIDER(textStyle), GTK_STYLE_PROVIDER_PRIORITY_APPLICATION);
    g_signal_connect(preeditOwner, "preedit-changed", G_CALLBACK(+[](GObject*, const char* value, Field* self) {
      self->composing = *value != '\0';
    }), this);
    focus = gtk_event_controller_focus_new();
    g_signal_connect(focus, "enter", G_CALLBACK(+[](GtkEventControllerFocus*, Field* self) {
      self->owner.pendingFocus_ = PEACH_NODE_NONE;
      self->send("focus");
    }), this);
    g_signal_connect(focus, "leave", G_CALLBACK(+[](GtkEventControllerFocus*, Field* self) {
      self->blur();
    }), this);
    gtk_widget_add_controller(control, focus);
    keys = gtk_event_controller_key_new();
    gtk_event_controller_set_propagation_phase(keys, GTK_PHASE_CAPTURE);
    g_signal_connect(keys, "key-pressed", G_CALLBACK(+[](GtkEventControllerKey*, guint key, guint,
        GdkModifierType modifiers, Field* self) -> gboolean {
      const auto* name = gdk_keyval_name(key);
      if (name) self->send("keyPress", key == GDK_KEY_Return || key == GDK_KEY_KP_Enter ? "Enter" : name, modifiers);
      return FALSE;
    }), this);
    gtk_widget_add_controller(control, keys);

    mount(owner.layer_, widget);
  }

  ~Field() {
    g_signal_handlers_disconnect_by_data(focus, this);
    g_signal_handlers_disconnect_by_data(keys, this);
    g_signal_handlers_disconnect_by_data(preeditOwner, this);
    g_signal_handlers_disconnect_by_data(control, this);
    if (buffer) g_signal_handlers_disconnect_by_data(buffer, this);
    if (drop) g_signal_handlers_disconnect_by_data(drop, this);
    auto* root = gtk_widget_get_root(control);
    auto* focused = root ? gtk_root_get_focus(root) : nullptr;
    if (focused && (focused == control || gtk_widget_is_ancestor(focused, control)))
      gtk_widget_grab_focus(owner.canvas_);
    g_object_unref(textStyle);
  }

  void place(const peach_core_scene::ControlPlacement& next) {
    Slot::place(next);
    if (next.opacity && owner.pendingFocus_ == node && gtk_widget_grab_focus(control))
      owner.pendingFocus_ = PEACH_NODE_NONE;
  }

  void updateStyle(peach_core* core, uint64_t generation, const std::array<double, 4>& nextInsets) {
    if (styleGeneration == generation && insets == nextInsets) return;
    styleGeneration = generation;
    insets = nextInsets;
    const auto style = peach::desktop::resolveFieldStyle(core, node, authoredStyle);
    std::string sheet = "* {" + textCss(core, owner.canvas_, style) + "}";
    if (style.placeholder) {
      sheet += buffer
          ? " label { color:" + cssColor(*style.placeholder) + "; opacity:1; }"
          : " placeholder { color:" + cssColor(*style.placeholder) + "; }";
    }
    const bool rtl = gtk_widget_get_direction(control) == GTK_TEXT_DIR_RTL;
    const int top = std::lround(insets[0]), right = std::lround(insets[1]),
        bottom = std::lround(insets[2]), left = std::lround(insets[3]);
    if (buffer) {
      auto* view = GTK_TEXT_VIEW(control);
      gtk_text_view_set_top_margin(view, top);
      gtk_text_view_set_right_margin(view, right);
      gtk_text_view_set_bottom_margin(view, bottom);
      gtk_text_view_set_left_margin(view, left);
      gtk_widget_set_margin_top(placeholder, top);
      gtk_widget_set_margin_end(placeholder, rtl ? left : right);
      gtk_widget_set_margin_bottom(placeholder, bottom);
      gtk_widget_set_margin_start(placeholder, rtl ? right : left);
    } else {
      // on the text itself, so a press on the padding still places the caret
      sheet += " text { padding:" + std::to_string(top) + "px " + std::to_string(right) + "px " +
          std::to_string(bottom) + "px " + std::to_string(left) + "px; }";
    }
    if (appliedStyle != sheet) {
      appliedStyle = std::move(sheet);
      gtk_css_provider_load_from_string(textStyle, appliedStyle.c_str());
    }
    const bool center = style.align == "center";
    const bool trailing = style.align == "end" || style.align == (rtl ? "left" : "right");
    const float x = center ? 0.5f : trailing ? 1 : 0;
    if (buffer) {
      const auto justification = style.align == "justify" ? GTK_JUSTIFY_FILL
          : center ? GTK_JUSTIFY_CENTER : trailing ? GTK_JUSTIFY_RIGHT : GTK_JUSTIFY_LEFT;
      gtk_text_view_set_justification(GTK_TEXT_VIEW(control), justification);
      gtk_label_set_xalign(GTK_LABEL(placeholder), x);
    } else {
      gtk_entry_set_alignment(GTK_ENTRY(control), x);
    }
  }

  std::string text() const {
    if (!buffer) return gtk_editable_get_text(GTK_EDITABLE(control));
    GtkTextIter first, last;
    gtk_text_buffer_get_bounds(buffer, &first, &last);
    auto* value = gtk_text_buffer_get_text(buffer, &first, &last, FALSE);
    std::string result(value);
    g_free(value);
    return result;
  }

  std::pair<int, int> selection() const {
    int first, last;
    if (!buffer) {
      if (!gtk_editable_get_selection_bounds(GTK_EDITABLE(control), &first, &last))
        first = last = gtk_editable_get_position(GTK_EDITABLE(control));
    } else {
      GtkTextIter start, end;
      if (!gtk_text_buffer_get_selection_bounds(buffer, &start, &end)) {
        gtk_text_buffer_get_iter_at_mark(buffer, &start, gtk_text_buffer_get_insert(buffer));
        end = start;
      }
      first = gtk_text_iter_get_offset(&start);
      last = gtk_text_iter_get_offset(&end);
    }
    return {first, last};
  }

  void setText(const std::optional<std::string>& value, int start = -1, int end = -1) {
    auto current = text();
    const auto previous = selection();
    updating = true;
    if (value && *value != current) {
      current = *value;
      if (buffer) gtk_text_buffer_set_text(buffer, current.c_str(), current.size());
      else gtk_editable_set_text(GTK_EDITABLE(control), current.c_str());
    }
    if (start < 0) start = previous.first;
    else start = characterOffset(current, start);
    if (end < 0) end = previous.second;
    else end = characterOffset(current, end);
    if (buffer) {
      GtkTextIter first, last;
      gtk_text_buffer_get_iter_at_offset(buffer, &first, start);
      gtk_text_buffer_get_iter_at_offset(buffer, &last, end);
      gtk_text_buffer_select_range(buffer, &last, &first);
    } else {
      gtk_editable_select_region(GTK_EDITABLE(control), start, end);
    }
    updating = false;
    updatePlaceholder();
  }

  // gtk counts characters and also truncates programmatic writes. dom limits only user edits.
  void limitInsertion(void* sender, const char* value, int length, const auto& insert) {
    if (updating || maxLength < 0) return;
    const std::string_view incoming = length < 0 ? std::string_view(value) : std::string_view(value, length);
    const auto prefix = utf16Prefix(incoming, maxLength - utf16Offset(text(), maxLength));
    if (prefix.size() == incoming.size()) return;
    g_signal_stop_emission_by_name(sender, "insert-text");
    if (!prefix.empty()) insert(static_cast<int>(prefix.size()));
  }

  void updatePlaceholder() const {
    if (placeholder) gtk_widget_set_visible(placeholder, gtk_text_buffer_get_char_count(buffer) == 0);
  }

  void changed() {
    if (updating) return;
    ++eventCount;
    updatePlaceholder();
    send("change");
  }

  void selectionChanged() {
    const auto next = selection();
    if (next == lastSelection) return;
    lastSelection = next;
    send("selectionChange");
  }

  void submit() {
    auto* parent = &owner;
    const bool blur = submitBehavior == "blurAndSubmit";
    send("submitEditing");
    if (blur && parent->canvas_) gtk_widget_grab_focus(parent->canvas_);
  }

  void blur() {
    if (updating) return;
    auto* parent = &owner;
    const auto target = node;
    send("blur");
    const auto current = parent->fields_.find(target);
    if (current != parent->fields_.end()) current->second->send("endEditing");
  }

  void send(std::string_view name, std::string_view key = {}, GdkModifierType modifiers = {}) const {
    if (updating || !owner.emit) return;
    const auto value = text();
    const auto [start, end] = selection();
    owner.emit(node, name, {value, eventCount, utf16Offset(value, start), utf16Offset(value, end),
        key, modifiers});
  }

  Controls& owner;
  peach_node node;
  GtkWidget *widget = nullptr, *control = nullptr, *placeholder = nullptr;
  GtkEventController *focus = nullptr, *keys = nullptr;
  GObject* preeditOwner = nullptr;
  GtkDropTarget* drop = nullptr;
  GtkTextBuffer* buffer = nullptr;
  GtkCssProvider* textStyle = nullptr;
  TextStyle authoredStyle;
  std::optional<uint64_t> styleGeneration;
  std::array<double, 4> insets{};
  std::string appliedStyle;
  int eventCount = 0, domRevision = 0, maxLength = -1;
  bool updating = false, composing = false;
  std::string submitBehavior;
  std::pair<int, int> lastSelection = {-1, -1};
};

struct Controls::Toggle : Slot {
  Toggle(Controls& owner, peach_node node) : owner(owner), node(node), widget(gtk_switch_new()) {
    mount(owner.layer_, widget);
    g_signal_connect(widget, "notify::active", G_CALLBACK(+[](GObject*, GParamSpec*, Toggle* self) {
      if (!self->updating && self->owner.toggleChanged)
        self->owner.toggleChanged(self->node, gtk_switch_get_active(GTK_SWITCH(self->widget)));
    }), this);
  }

  Toggle(Controls& owner, peach_node node, bool radio)
      : owner(owner), node(node), widget(gtk_check_button_new()), style(gtk_css_provider_new()) {
    // gtk draws a radio for a grouped check button. the dom owns the actual group and its clicks.
    if (radio) {
      group = GTK_CHECK_BUTTON(g_object_ref_sink(gtk_check_button_new()));
      gtk_check_button_set_group(GTK_CHECK_BUTTON(widget), group);
    }
    gtk_widget_set_focusable(widget, FALSE);
    gtk_widget_set_can_target(widget, FALSE);
    if (auto* indicator = gtk_widget_get_first_child(widget))
      gtk_style_context_add_provider(gtk_widget_get_style_context(indicator),
          GTK_STYLE_PROVIDER(style), GTK_STYLE_PROVIDER_PRIORITY_APPLICATION);
    mount(owner.layer_, widget);
  }

  ~Toggle() {
    g_signal_handlers_disconnect_by_data(widget, this);
    g_clear_object(&group);
    g_clear_object(&style);
  }

  void configure(bool value, bool disabled, const std::string& label, const std::string& hint,
      std::optional<uint32_t> tint = std::nullopt) {
    updating = true;
    gtk_widget_set_sensitive(widget, !disabled);
    if (GTK_IS_SWITCH(widget)) gtk_switch_set_active(GTK_SWITCH(widget), value);
    else {
      gtk_check_button_set_active(GTK_CHECK_BUTTON(widget), value);
      if (style && appliedTint != tint) {
        appliedTint = tint;
        char css[128] = "";
        if (tint) {
          const uint32_t rgba = (*tint << 8) | (*tint >> 24);
          std::snprintf(css, sizeof css,
              "check:checked, radio:checked { background-image: none; background-color: #%08x; border-color: #%08x; }",
              rgba, rgba);
        }
        gtk_css_provider_load_from_string(style, css);
      }
    }
    gtk_accessible_update_property(GTK_ACCESSIBLE(widget),
        GTK_ACCESSIBLE_PROPERTY_LABEL, label.c_str(), GTK_ACCESSIBLE_PROPERTY_DESCRIPTION, hint.c_str(), -1);
    updating = false;
  }

  Controls& owner;
  peach_node node;
  GtkWidget* widget;
  GtkCheckButton* group = nullptr;
  GtkCssProvider* style = nullptr;
  std::optional<uint32_t> appliedTint;
  bool updating = false;
};

struct Controls::Spinner : Slot {
  explicit Spinner(GtkFixed* owner) : widget(gtk_spinner_new()),
      style(gtk_css_provider_new()) {
    gtk_widget_set_can_target(widget, FALSE);
    gtk_style_context_add_provider(gtk_widget_get_style_context(widget), GTK_STYLE_PROVIDER(style),
        GTK_STYLE_PROVIDER_PRIORITY_APPLICATION);
    mount(owner, widget);
  }

  ~Spinner() { g_object_unref(style); }

  GtkWidget* widget;
  GtkCssProvider* style;
  int size = 16;
};

struct Controls::Terminal : Slot {
  Terminal(Controls& owner, peach_node node)
      : owner(owner), node(node),
        native(static_cast<TerminalWidget*>(g_object_new(terminal_widget_get_type(), nullptr))) {
    auto* widget = GTK_WIDGET(native);
    gtk_accessible_update_property(GTK_ACCESSIBLE(widget), GTK_ACCESSIBLE_PROPERTY_LABEL, "Terminal output", -1);
    mount(owner.layer_, widget);
    native->user = this;
    native->resized = [](TerminalWidget* native) {
      auto& entry = *static_cast<Terminal*>(native->user);
      auto* terminal = VTE_TERMINAL(native);
      const int cols = vte_terminal_get_column_count(terminal);
      const int rows = vte_terminal_get_row_count(terminal);
      if (cols == entry.cols && rows == entry.rows) return;
      entry.cols = cols;
      entry.rows = rows;
      if (entry.owner.terminalViewport) entry.owner.terminalViewport(entry.node, cols, rows);
    };
    g_signal_connect(widget, "commit", G_CALLBACK(+[](VteTerminal*, const char* bytes,
        guint size, Terminal* entry) {
      if (!entry->owner.terminalInput) return;
      auto* encoded = g_base64_encode(reinterpret_cast<const guchar*>(bytes), size);
      entry->owner.terminalInput(entry->node, encoded);
      g_free(encoded);
    }), this);
  }

  Controls& owner;
  peach_node node;
  TerminalWidget* native;
  int cols = 0, rows = 0;
};

struct Controls::Menu : Slot {
  Menu(Controls& owner, peach_node node) : owner(owner), node(node), widget(gtk_menu_button_new()) {
    gtk_style_context_add_provider(gtk_widget_get_style_context(gtk_widget_get_first_child(widget)),
        GTK_STYLE_PROVIDER(textStyle), GTK_STYLE_PROVIDER_PRIORITY_APPLICATION);
    mount(owner.layer_, widget);
  }
  ~Menu() { g_object_unref(textStyle); }

  void updateStyle(peach_core* core, uint64_t generation) {
    if (std::exchange(styleGeneration, generation) == generation) return;
    const auto sheet = "* {min-height:0;" + textCss(core, owner.canvas_,
        peach::desktop::resolveFieldStyle(core, node, {})) + "}";
    gtk_css_provider_load_from_string(textStyle, sheet.c_str());
  }

  // gtk reads one underscore as a mnemonic
  static std::string literal(const std::string& label) {
    std::string text;
    for (char c : label) text.append(c == '_' ? 2 : 1, c);
    return text;
  }

  // leaves are numbered in order, the number the app gets back
  GMenu* model(const std::vector<MenuEntry>& entries, GActionMap* actions, int& next) {
    auto* menu = g_menu_new();
    // gtk folds loose items into the section above them, so each run of them is its own
    GMenu* run = nullptr;
    for (const auto& entry : entries) {
      if (entry.children && entry.inlined) {
        auto* children = model(*entry.children, actions, next);
        g_menu_append_section(menu, entry.label.empty() ? nullptr : entry.label.c_str(), G_MENU_MODEL(children));
        g_object_unref(children);
        run = nullptr;
        continue;
      }
      if (!run) {
        run = g_menu_new();
        g_menu_append_section(menu, nullptr, G_MENU_MODEL(run));
        g_object_unref(run);
      }
      if (entry.children) {
        auto* children = model(*entry.children, actions, next);
        g_menu_append_submenu(run, literal(entry.label).c_str(), G_MENU_MODEL(children));
        g_object_unref(children);
        continue;
      }
      const auto name = "i" + std::to_string(next++);
      auto* action = entry.checked
          ? g_simple_action_new_stateful(name.c_str(), nullptr, g_variant_new_boolean(*entry.checked))
          : g_simple_action_new(name.c_str(), nullptr);
      g_simple_action_set_enabled(action, !entry.disabled);
      g_signal_connect(action, "activate", G_CALLBACK(+[](GSimpleAction* action, GVariant*, Menu* self) {
        if (self->owner.menuSelected)
          self->owner.menuSelected(self->node, std::atoi(g_action_get_name(G_ACTION(action)) + 1));
      }), this);
      g_action_map_add_action(actions, G_ACTION(action));
      g_object_unref(action);
      g_menu_append(run, literal(entry.label).c_str(), ("menu." + name).c_str());
    }
    return menu;
  }

  Controls& owner;
  peach_node node;
  GtkWidget* widget;
  GtkCssProvider* textStyle = gtk_css_provider_new();
  uint64_t styleGeneration = 0;
};

void Controls::menu(peach_node node, const std::string& label, const std::string& description, bool enabled,
    const std::vector<MenuEntry>& entries) {
  auto& entry = menus_[node];
  if (!entry) entry = std::make_unique<Menu>(*this, node);
  auto* actions = g_simple_action_group_new();
  int next = 0;
  auto* model = entry->model(entries, G_ACTION_MAP(actions), next);
  gtk_widget_insert_action_group(entry->widget, "menu", G_ACTION_GROUP(actions));
  auto* button = GTK_MENU_BUTTON(entry->widget);
  // gtk's sliding pages are named by label, so two submenus with one label would share a page
  gtk_menu_button_set_popover(button,
      gtk_popover_menu_new_from_model_full(G_MENU_MODEL(model), GTK_POPOVER_MENU_NESTED));
  if (label.empty()) gtk_menu_button_set_icon_name(button, "view-more-symbolic");
  else gtk_menu_button_set_label(button, label.c_str());
  gtk_menu_button_set_can_shrink(button, true);
  gtk_widget_set_sensitive(entry->widget, enabled);
  if (!description.empty())
    gtk_accessible_update_property(GTK_ACCESSIBLE(entry->widget), GTK_ACCESSIBLE_PROPERTY_LABEL,
        description.c_str(), -1);
  g_object_unref(model);
  g_object_unref(actions);
}

struct Controls::Select : Slot {
  struct Option {
    std::string key, label;
    bool disabled;
    bool operator==(const Option&) const = default;
  };

  Select(Controls& owner, peach_node node)
      : owner(owner), node(node), widget(gtk_drop_down_new(nullptr, nullptr)) {
    auto* rows = gtk_signal_list_item_factory_new();
    g_signal_connect(rows, "setup", G_CALLBACK(+[](GtkListItemFactory*, GtkListItem* row, gpointer) {
      auto* box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
      auto* label = gtk_label_new(nullptr);
      gtk_label_set_xalign(GTK_LABEL(label), 0);
      gtk_widget_set_hexpand(label, TRUE);
      gtk_box_append(GTK_BOX(box), label);
      gtk_box_append(GTK_BOX(box), gtk_image_new_from_icon_name("object-select-symbolic"));
      gtk_list_item_set_child(row, box);
    }), nullptr);
    g_signal_connect(rows, "bind", G_CALLBACK(+[](GtkListItemFactory*, GtkListItem* row, Select* self) {
      const auto index = gtk_list_item_get_position(row);
      auto* box = gtk_list_item_get_child(row);
      const auto& option = self->options[index];
      gtk_label_set_text(GTK_LABEL(gtk_widget_get_first_child(box)), option.label.c_str());
      auto* check = self->checks[index] = gtk_widget_get_last_child(box);
      gtk_widget_set_opacity(check, index == gtk_drop_down_get_selected(GTK_DROP_DOWN(self->widget)));
      gtk_widget_set_visible(gtk_widget_get_parent(box), !option.key.empty());
      setDirection(box, gtk_widget_get_direction(self->widget));
      gtk_widget_set_sensitive(box, !option.disabled);
      gtk_list_item_set_activatable(row, !option.disabled);
      gtk_list_item_set_selectable(row, !option.disabled);
    }), this);
    g_signal_connect(rows, "unbind", G_CALLBACK(+[](GtkListItemFactory*, GtkListItem* row, Select* self) {
      self->checks.erase(gtk_list_item_get_position(row));
    }), this);
    gtk_drop_down_set_list_factory(GTK_DROP_DOWN(widget), rows);
    g_object_unref(rows);
    // gtk's own label never shrinks, which pushes the arrow out of a narrow field
    auto* field = gtk_signal_list_item_factory_new();
    g_signal_connect(field, "setup", G_CALLBACK(+[](GtkListItemFactory*, GtkListItem* item, gpointer) {
      auto* label = gtk_label_new(nullptr);
      gtk_label_set_xalign(GTK_LABEL(label), 0);
      gtk_label_set_ellipsize(GTK_LABEL(label), PANGO_ELLIPSIZE_END);
      gtk_list_item_set_child(item, label);
    }), nullptr);
    g_signal_connect(field, "bind", G_CALLBACK(+[](GtkListItemFactory*, GtkListItem* item, Select* self) {
      auto* label = gtk_list_item_get_child(item);
      gtk_label_set_text(GTK_LABEL(label), gtk_string_object_get_string(GTK_STRING_OBJECT(gtk_list_item_get_item(item))));
      gtk_widget_set_direction(label, gtk_widget_get_direction(self->widget));
    }), this);
    gtk_drop_down_set_factory(GTK_DROP_DOWN(widget), field);
    g_object_unref(field);
    gtk_style_context_add_provider(gtk_widget_get_style_context(gtk_widget_get_first_child(widget)),
        GTK_STYLE_PROVIDER(textStyle), GTK_STYLE_PROVIDER_PRIORITY_APPLICATION);
    g_signal_connect(widget, "notify::selected", G_CALLBACK(+[](GtkDropDown* menu, GParamSpec*, Select* self) {
      self->showSelected();
      const auto index = gtk_drop_down_get_selected(menu);
      if (self->updating || index >= self->options.size()) return;
      self->owner.containerEvent(self->node, "change", "{\"key\":" + json(self->options[index].key) +
          ",\"eventCount\":" + std::to_string(++self->events) + "}");
    }), this);
    mount(owner.layer_, widget);
  }

  ~Select() {
    g_signal_handlers_disconnect_by_data(widget, this);
    g_signal_handlers_disconnect_by_data(gtk_drop_down_get_list_factory(GTK_DROP_DOWN(widget)), this);
    g_signal_handlers_disconnect_by_data(gtk_drop_down_get_factory(GTK_DROP_DOWN(widget)), this);
    g_object_unref(textStyle);
  }

  void updateStyle(peach_core* core, uint64_t generation) {
    if (std::exchange(styleGeneration, generation) == generation) return;
    const auto style = peach::desktop::resolveFieldStyle(core, node, {});
    auto sheet = "* {" + textCss(core, owner.canvas_, style) + "}";
    if (appliedStyle != sheet) {
      appliedStyle = std::move(sheet);
      gtk_css_provider_load_from_string(textStyle, appliedStyle.c_str());
    }
    setDirection(widget, peach::desktop::computedCssValue(core, node, "direction") == "rtl"
        ? GTK_TEXT_DIR_RTL : GTK_TEXT_DIR_LTR);
  }

  // gtk gives each widget its own direction
  static void setDirection(GtkWidget* widget, GtkTextDirection direction) {
    gtk_widget_set_direction(widget, direction);
    for (auto* child = gtk_widget_get_first_child(widget); child; child = gtk_widget_get_next_sibling(child))
      setDirection(child, direction);
  }

  void showSelected() {
    const auto selected = gtk_drop_down_get_selected(GTK_DROP_DOWN(widget));
    for (const auto& [index, check] : checks) gtk_widget_set_opacity(check, index == selected);
  }

  void configure(const peach_container::DomSelect& field) {
    updating = true;
    events = int64_t(field.acknowledged);
    guint selected = GTK_INVALID_LIST_POSITION;
    std::vector<Option> next;
    for (const auto& option : field.options) {
      if (option.key == field.selection) selected = next.size();
      next.push_back({std::string(option.key), std::string(option.label), option.disabled});
    }
    // gtk always selects something, so nothing chosen is a row of its own that the list hides
    if (selected == GTK_INVALID_LIST_POSITION && !next.empty()) {
      next.insert(next.begin(), {"", "", true});
      selected = 0;
    }
    auto* menu = GTK_DROP_DOWN(widget);
    if (next != options) {
      options = std::move(next);
      auto* model = gtk_string_list_new(nullptr);
      for (const auto& option : options) gtk_string_list_append(model, option.label.c_str());
      gtk_drop_down_set_model(menu, G_LIST_MODEL(model));
      g_object_unref(model);
    }
    gtk_drop_down_set_selected(menu, selected);
    gtk_widget_set_sensitive(widget, !field.disabled);
    gtk_accessible_update_property(GTK_ACCESSIBLE(widget), GTK_ACCESSIBLE_PROPERTY_LABEL,
        std::string(field.label).c_str(), -1);
    updating = false;
  }

  Controls& owner;
  peach_node node;
  GtkWidget* widget;
  std::vector<Option> options;
  std::map<guint, GtkWidget*> checks;
  GtkCssProvider* textStyle = gtk_css_provider_new();
  std::string appliedStyle;
  std::optional<uint64_t> styleGeneration;
  int64_t events = 0;
  bool updating = false;
};

void Controls::select(peach_node node, const peach_container::DomSelect& field) {
  if (!field.mounted) {
    selects_.erase(node);
    return;
  }
  auto& control = selects_[node];
  if (!control) control = std::make_unique<Select>(*this, node);
  control->configure(field);
}

void Controls::setDropEnabled(peach_node node, bool enabled) {
  const auto entry = fields_.find(node);
  if (entry == fields_.end()) return;
  auto& field = *entry->second;
  if (!field.drop && enabled) {
    field.drop = gtk_drop_target_new(GDK_TYPE_FILE_LIST, GDK_ACTION_COPY);
    g_signal_connect(field.drop, "drop", G_CALLBACK(+[](GtkDropTarget*, const GValue* value,
        double, double, Field* self) -> gboolean {
      std::vector<std::string> paths;
      auto* list = static_cast<GdkFileList*>(g_value_get_boxed(value));
      for (auto* item = gdk_file_list_get_files(list); item; item = item->next) {
        if (auto* path = g_file_get_path(G_FILE(item->data))) {
          paths.emplace_back(path);
          g_free(path);
        }
      }
      if (paths.empty() || !self->owner.filesDropped) return FALSE;
      self->owner.filesDropped(self->node, paths);
      return TRUE;
    }), &field);
    gtk_event_controller_set_propagation_phase(GTK_EVENT_CONTROLLER(field.drop), GTK_PHASE_CAPTURE);
    gtk_widget_add_controller(field.control, GTK_EVENT_CONTROLLER(field.drop));
  } else if (field.drop && !enabled) {
    gtk_widget_remove_controller(field.control, GTK_EVENT_CONTROLLER(field.drop));
    field.drop = nullptr;
  }
}

struct Controls::IFrame : Slot {
  IFrame(Controls& owner, const WebKit& api, peach_node node, bool software, bool page)
      : owner(owner), api(api), node(node),
        view(reinterpret_cast<WebKitWebView*>(api.webkit_web_view_new())),
        manager(api.webkit_web_view_get_user_content_manager(view)) {
    if (software)
      api.webkit_settings_set_hardware_acceleration_policy(
          api.webkit_web_view_get_settings(view), WEBKIT_HARDWARE_ACCELERATION_POLICY_NEVER);
    mount(owner.layer_, GTK_WIDGET(view));
    const GdkRGBA clear{0, 0, 0, 0};
    api.webkit_web_view_set_background_color(view, &clear);
    if (page) {
      watchPage();
      return;
    }
    // the frame document cannot post lifecycle events to the host world
    g_signal_connect(manager, "script-message-received::oneFrameLoad", G_CALLBACK(+[](
        WebKitUserContentManager*, JSCValue*, IFrame* self) {
      self->owner.containerEvent(self->node, "load", "{}");
    }), this);
    api.webkit_user_content_manager_register_script_message_handler(manager, "oneFrameLoad", "oneFrame");
    auto* script = api.webkit_user_script_new_for_world(
        "document.addEventListener('load', event => {"
        "if (event.isTrusted && event.target instanceof HTMLIFrameElement)"
        "window.webkit.messageHandlers.oneFrameLoad.postMessage(null);"
        "}, true);",
        WEBKIT_USER_CONTENT_INJECT_TOP_FRAME, WEBKIT_USER_SCRIPT_INJECT_AT_DOCUMENT_START,
        "oneFrame", nullptr, nullptr);
    api.webkit_user_content_manager_add_script(manager, script);
    api.webkit_user_script_unref(script);
  }

  void watchPage() {
    g_signal_connect(manager, "script-message-received::oneWebView", G_CALLBACK(+[](
        WebKitUserContentManager*, JSCValue* value, IFrame* self) {
      char* data = self->api.jsc_value_to_string(value);
      self->emit("onMessage", "{\"data\":" + json(data ? data : "") + "}");
      g_free(data);
    }), this);
    api.webkit_user_content_manager_register_script_message_handler(manager, "oneWebView", nullptr);
    g_signal_connect(view, "load-changed", G_CALLBACK(+[](
        WebKitWebView*, WebKitLoadEvent event, IFrame* self) {
      if (event == WEBKIT_LOAD_STARTED) self->emit("onLoadingStart", self->navigation());
      else if (event == WEBKIT_LOAD_COMMITTED) {
        auto* resource = self->api.webkit_web_view_get_main_resource(self->view);
        auto* response = resource ? self->api.webkit_web_resource_get_response(resource) : nullptr;
        const auto status = response ? self->api.webkit_uri_response_get_status_code(response) : 0;
        if (status >= 400) self->emit("onHttpError", "{\"statusCode\":" + std::to_string(status) + "}");
      } else if (event == WEBKIT_LOAD_FINISHED) self->emit("onLoadingFinish", self->navigation());
    }), this);
    g_signal_connect(view, "load-failed", G_CALLBACK(+[](
        WebKitWebView*, WebKitLoadEvent, char*, GError* error, IFrame* self) -> gboolean {
      self->emit("onLoadingError", "{\"description\":" + json(error ? error->message : "") + "}");
      return FALSE;
    }), this);
    g_signal_connect(view, "web-process-terminated", G_CALLBACK(+[](
        WebKitWebView*, WebKitWebProcessTerminationReason, IFrame* self) {
      self->emit("onContentProcessDidTerminate", "{}");
    }), this);
  }

  std::string navigation() const {
    const char* uri = api.webkit_web_view_get_uri(view);
    const char* title = api.webkit_web_view_get_title(view);
    return "{\"url\":" + json(uri ? uri : "") + ",\"title\":" + json(title ? title : "") +
        ",\"canGoBack\":" + (api.webkit_web_view_can_go_back(view) ? "true" : "false") +
        ",\"canGoForward\":" + (api.webkit_web_view_can_go_forward(view) ? "true" : "false") + "}";
  }

  void emit(const char* event, std::string payload) {
    if (owner.webViewEvent) owner.webViewEvent(node, event, std::move(payload));
  }

  void load(Controls::WebPage next) {
    if (next.script != page.script || !scripted) {
      api.webkit_user_content_manager_remove_all_scripts(manager);
      addScript(webViewBridge, WEBKIT_USER_SCRIPT_INJECT_AT_DOCUMENT_START);
      if (!next.script.empty()) addScript(next.script.c_str(), WEBKIT_USER_SCRIPT_INJECT_AT_DOCUMENT_END);
      scripted = true;
    }
    const bool reload = next.uri != page.uri || next.html != page.html || next.base != page.base;
    page = std::move(next);
    if (!reload) return;
    if (page.uri.empty())
      api.webkit_web_view_load_html(view, page.html.c_str(), page.base.empty() ? nullptr : page.base.c_str());
    else api.webkit_web_view_load_uri(view, page.uri.c_str());
  }

  void addScript(const char* source, WebKitUserScriptInjectionTime time) {
    auto* script = api.webkit_user_script_new(source, WEBKIT_USER_CONTENT_INJECT_TOP_FRAME, time, nullptr, nullptr);
    api.webkit_user_content_manager_add_script(manager, script);
    api.webkit_user_script_unref(script);
  }

  ~IFrame() {
    g_signal_handlers_disconnect_by_data(view, this);
    g_signal_handlers_disconnect_by_data(manager, this);
  }

  Controls& owner;
  const WebKit& api;
  peach_node node;
  WebKitWebView* view;
  WebKitUserContentManager* manager;
  std::string document;
  Controls::WebPage page;
  bool scripted = false;
};

Controls::Controls() = default;
Controls::~Controls() = default;

GtkWidget* Controls::accessibilityPeer(peach_node node) const {
  if (const auto field = fields_.find(node); field != fields_.end()) return field->second->control;
  if (const auto toggle = toggles_.find(node); toggle != toggles_.end()) return toggle->second->widget;
  if (const auto spinner = spinners_.find(node); spinner != spinners_.end()) return spinner->second->widget;
  if (const auto terminal = terminals_.find(node); terminal != terminals_.end()) return GTK_WIDGET(terminal->second->native);
  if (const auto menu = menus_.find(node); menu != menus_.end()) return menu->second->widget;
  if (const auto select = selects_.find(node); select != selects_.end()) return select->second->widget;
  if (const auto frame = iframes_.find(node); frame != iframes_.end()) return GTK_WIDGET(frame->second->view);
  return nullptr;
}

bool Controls::composing(peach_node node) const {
  const auto field = fields_.find(node);
  return field != fields_.end() && field->second->composing;
}

void Controls::attach(GtkFixed* layer, GtkWidget* canvas) {
  layer_ = layer;
  canvas_ = canvas;
}

void Controls::detach() {
  pendingFocus_ = PEACH_NODE_NONE;
  fields_.clear();
  toggles_.clear();
  spinners_.clear();
  terminals_.clear();
  menus_.clear();
  selects_.clear();
  iframes_.clear();
  pendingIFrames_.clear();
  layer_ = nullptr;
  canvas_ = nullptr;
}

void Controls::removeInput(peach_node node) {
  if (pendingFocus_ == node) pendingFocus_ = PEACH_NODE_NONE;
  fields_.erase(node);
}

void Controls::systemFontChanged() {
  for (auto& [node, field] : fields_) field->styleGeneration.reset();
  for (auto& [node, select] : selects_) select->styleGeneration.reset();
}

void Controls::configure(peach_node node, const Props& props) {
  auto& field = fields_[node];
  if (!field || bool(field->buffer) != props.multiline) {
    field.reset();
    field = std::make_unique<Field>(*this, node, props.multiline);
    if (props.autoFocus) pendingFocus_ = node;
  }
  if (std::exchange(field->domRevision, props.domRevision) != props.domRevision) field->eventCount = 0;
  field->authoredStyle = props.style;
  field->styleGeneration.reset();
  field->maxLength = props.maxLength;
  gtk_widget_set_sensitive(field->control, !props.disabled);
  GtkInputPurpose purpose = GTK_INPUT_PURPOSE_FREE_FORM;
  const auto& keyboard = props.keyboardType;
  const bool digits = keyboard == "number-pad";
  int hints = props.showSoftInput ? GTK_INPUT_HINT_NONE : GTK_INPUT_HINT_INHIBIT_OSK;
  if (props.secure) {
    purpose = digits ? GTK_INPUT_PURPOSE_PIN : GTK_INPUT_PURPOSE_PASSWORD;
    hints |= GTK_INPUT_HINT_PRIVATE | GTK_INPUT_HINT_NO_SPELLCHECK;
  } else {
    if (digits) purpose = GTK_INPUT_PURPOSE_DIGITS;
    else if (keyboard == "numeric" || keyboard == "decimal-pad") purpose = GTK_INPUT_PURPOSE_NUMBER;
    else if (keyboard == "email-address") purpose = GTK_INPUT_PURPOSE_EMAIL;
    else if (keyboard == "url") purpose = GTK_INPUT_PURPOSE_URL;
    else if (keyboard == "phone-pad") purpose = GTK_INPUT_PURPOSE_PHONE;
    if (props.spellCheck)
      hints |= *props.spellCheck ? GTK_INPUT_HINT_SPELLCHECK : GTK_INPUT_HINT_NO_SPELLCHECK;
    if (props.autoCapitalize == "characters") hints |= GTK_INPUT_HINT_UPPERCASE_CHARS;
    else if (props.autoCapitalize == "words") hints |= GTK_INPUT_HINT_UPPERCASE_WORDS;
    else if (props.autoCapitalize == "sentences" || props.autoCapitalize == "on")
      hints |= GTK_INPUT_HINT_UPPERCASE_SENTENCES;
  }
  g_object_set(field->control, "input-purpose", purpose, "input-hints", hints, nullptr);
  field->submitBehavior = props.submitBehavior.empty()
      ? props.multiline ? "newline" : "blurAndSubmit"
      : props.submitBehavior;
  gtk_accessible_update_property(GTK_ACCESSIBLE(field->control), GTK_ACCESSIBLE_PROPERTY_LABEL,
      props.label.empty() ? props.placeholder.c_str() : props.label.c_str(), -1);
  if (props.multiline) {
    auto* scroller = GTK_SCROLLED_WINDOW(gtk_overlay_get_child(GTK_OVERLAY(field->widget)));
    gtk_scrolled_window_set_policy(scroller, GTK_POLICY_NEVER,
        props.rows == 1 ? GTK_POLICY_EXTERNAL : GTK_POLICY_AUTOMATIC);
    gtk_label_set_text(GTK_LABEL(field->placeholder), props.placeholder.c_str());
    gtk_widget_set_valign(field->placeholder, props.rows == 1 ? GTK_ALIGN_CENTER : GTK_ALIGN_START);
    gtk_text_view_set_editable(GTK_TEXT_VIEW(field->control), props.editable);
  } else {
    gtk_entry_set_placeholder_text(GTK_ENTRY(field->control), props.placeholder.c_str());
    gtk_entry_set_visibility(GTK_ENTRY(field->control), !props.secure);
    gtk_editable_set_editable(GTK_EDITABLE(field->control), props.editable);
  }
  if (props.eventCount == field->eventCount && props.text && *props.text != field->text())
    field->setText(props.text);
  field->updatePlaceholder();
}

void Controls::command(peach_node node, std::string_view name, int count,
    const std::optional<std::string>& text, int start, int end) {
  const auto entry = fields_.find(node);
  if (entry == fields_.end()) return;
  auto& field = *entry->second;
  if (name == "focus") {
    pendingFocus_ = field.placement.opacity && gtk_widget_grab_focus(field.control) ? PEACH_NODE_NONE : node;
  } else if (name == "blur") {
    if (pendingFocus_ == node) pendingFocus_ = PEACH_NODE_NONE;
    if (auto* focus = gtk_root_get_focus(gtk_widget_get_root(canvas_));
        focus && (focus == field.control || gtk_widget_is_ancestor(focus, field.control)))
      gtk_widget_grab_focus(canvas_);
  } else if (name == "setTextAndSelection" && count == field.eventCount) {
    field.setText(text, start, end);
  }
}

bool Controls::fill(peach_node node, const std::string& value) {
  const auto entry = fields_.find(node);
  if (entry == fields_.end()) return false;
  auto& field = *entry->second;
  const bool editable = field.buffer ? gtk_text_view_get_editable(GTK_TEXT_VIEW(field.control))
      : gtk_editable_get_editable(GTK_EDITABLE(field.control));
  if (!editable || !gtk_widget_grab_focus(field.control)) return false;
  const auto next = field.maxLength < 0 ? std::string_view(value) : utf16Prefix(value, field.maxLength);
  if (next != field.text()) {
    field.setText(std::string(next));
    field.changed();
  }
  return true;
}

void Controls::toggle(peach_node node, bool value, bool disabled, const std::string& label,
    const std::string& hint) {
  auto& control = toggles_[node];
  if (!control || !GTK_IS_SWITCH(control->widget)) control = std::make_unique<Toggle>(*this, node);
  control->configure(value, disabled, label, hint);
}

void Controls::checkable(peach_node node, const peach_container::DomCheckable& field) {
  if (!field.mounted) return removeToggle(node);
  auto& control = toggles_[node];
  if (!control || !GTK_IS_CHECK_BUTTON(control->widget) || bool(control->group) != field.radio)
    control = std::make_unique<Toggle>(*this, node, field.radio);
  const auto tint = field.tint.type == peach_container::Color::Type::argb
      ? std::optional(field.tint.argb) : std::nullopt;
  control->configure(field.checked, field.disabled, std::string(field.label), std::string(field.hint), tint);
}

void Controls::removeToggle(peach_node node) { toggles_.erase(node); }

void Controls::spinner(peach_node node, bool animating, bool hidesWhenStopped, bool large,
    std::optional<uint32_t> color) {
  auto& spinner = spinners_[node];
  if (!spinner) spinner = std::make_unique<Spinner>(layer_);
  spinner->size = large ? 32 : 16;
  char css[64] = "";
  if (color) {
    const uint32_t rgba = (*color << 8) | (*color >> 24);
    std::snprintf(css, sizeof css, "spinner { color: #%08x; }", rgba);
  }
  gtk_css_provider_load_from_string(spinner->style, css);
  gtk_spinner_set_spinning(GTK_SPINNER(spinner->widget), animating);
  gtk_widget_set_visible(spinner->widget, animating || !hidesWhenStopped);
}

int Controls::intrinsicSize(peach_node node) const {
  const auto entry = spinners_.find(node);
  return entry == spinners_.end() ? 0 : entry->second->size;
}

void Controls::terminal(peach_node node, bool inputEnabled, const std::string& foreground,
    const std::string& background) {
  auto& entry = terminals_[node];
  if (!entry) entry = std::make_unique<Terminal>(*this, node);
  auto* terminal = VTE_TERMINAL(entry->native);
  vte_terminal_set_input_enabled(terminal, inputEnabled);
  GdkRGBA fg, bg;
  vte_terminal_set_colors(terminal, gdk_rgba_parse(&fg, foreground.c_str()) ? &fg : nullptr,
      gdk_rgba_parse(&bg, background.c_str()) ? &bg : nullptr, nullptr, 0);
}

void Controls::terminalFeed(peach_node node, std::span<const uint8_t> bytes) {
  const auto entry = terminals_.find(node);
  if (entry == terminals_.end() || bytes.empty()) return;
  vte_terminal_feed(VTE_TERMINAL(entry->second->native),
      reinterpret_cast<const char*>(bytes.data()), bytes.size());
}

void Controls::iframe(peach_node node, const std::string& html, const std::string& title,
    bool software) {
  pendingIFrames_.insert_or_assign(node, IFrameSpec{html, title, software});
}

void Controls::webView(peach_node node, WebPage page, bool software) {
  pendingIFrames_.insert_or_assign(node, IFrameSpec{{}, {}, software, std::move(page)});
}

void Controls::webViewCommand(peach_node node, std::string_view command, const std::string& argument) {
  const auto entry = iframes_.find(node);
  if (entry == iframes_.end()) return;
  auto& frame = *entry->second;
  if (command == "goBack") frame.api.webkit_web_view_go_back(frame.view);
  else if (command == "goForward") frame.api.webkit_web_view_go_forward(frame.view);
  else if (command == "reload") frame.api.webkit_web_view_reload(frame.view);
  else if (command == "injectJavaScript")
    frame.api.webkit_web_view_evaluate_javascript(frame.view, argument.c_str(), -1, nullptr, nullptr,
        nullptr, nullptr, nullptr);
}

void Controls::removeIFrame(peach_node node) {
  pendingIFrames_.erase(node);
  iframes_.erase(node);
}

bool Controls::iframeOwnsFocus() const {
  if (iframes_.empty()) return false;
  auto* focus = gtk_root_get_focus(gtk_widget_get_root(canvas_));
  const auto type = iframes_.begin()->second->api.webkit_web_view_get_type();
  return focus && (G_TYPE_CHECK_INSTANCE_TYPE(focus, type) ||
      gtk_widget_get_ancestor(focus, type));
}

void Controls::layout(peach_core* core, peach_surface surface, peach_node dialog,
    std::span<const peach_node> elsewhere) {
  // webkit may round-trip on wayland, so mount after gdk has finished its prepared read.
  for (auto& [node, spec] : std::exchange(pendingIFrames_, {})) {
    const auto* api = webKit();
    if (!api) continue;
    auto& frame = iframes_[node];
    if (!frame) frame = std::make_unique<IFrame>(*this, *api, node, spec.software, !!spec.page);
    if (spec.page) {
      frame->load(std::move(*spec.page));
      continue;
    }
    gtk_accessible_update_property(GTK_ACCESSIBLE(frame->view), GTK_ACCESSIBLE_PROPERTY_LABEL,
        spec.title.c_str(), -1);
    if (frame->document == spec.html) continue;
    frame->document = std::move(spec.html);
    frame->api.webkit_web_view_load_html(frame->view, frame->document.c_str(), nullptr);
  }
  if (fields_.empty() && toggles_.empty() && spinners_.empty() && terminals_.empty() &&
      menus_.empty() && selects_.empty() && iframes_.empty()) return;
  const auto generation = peach_css_generation(core);
  for (auto& [node, field] : fields_)
    field->updateStyle(core, generation, controlInsets(core, surface, node));
  const auto place = [&](const auto& entry) {
    const auto position = measureControl(core, surface, entry.first, dialog);
    if (!position) return true;
    entry.second->place(*position);
    if (position->opacity)
      entry.second->cover(controlCovers(core, surface, entry.first, dialog, position->clip, elsewhere));
    return false;
  };
  std::erase_if(fields_, place);
  std::erase_if(toggles_, place);
  std::erase_if(spinners_, place);
  std::erase_if(terminals_, place);
  for (auto& [node, menu] : menus_) menu->updateStyle(core, generation);
  std::erase_if(menus_, place);
  for (auto& [node, select] : selects_) select->updateStyle(core, generation);
  std::erase_if(selects_, place);
  for (auto& entry : iframes_)
    if (place(entry)) entry.second->place({});
}

}  // namespace peach::linux_host
