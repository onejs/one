#include "Desktop.h"

#include "../closure/inline-text.h"
#include "../core/core.h"
#include "../core/css.h"
#include "../peach_core_closure.h"
#include "../peach_core_css.h"
#include "../peach_core_focus.h"
#include "../peach_core_gesture.h"
#include "../peach_core_image.h"
#include "../mount/PeachMeasurement.h"
#include "../peach_core_mount.h"
#include "../../native/core/peach_core_scroll.h"
#include "../../native/core/peach_core_text.h"
#include "peach_core_closure_fields.h"

#include "include/core/SkFontScanner.h"
#include "include/ports/SkFontMgr_fontconfig.h"
#include "include/ports/SkFontScanner_FreeType.h"
#include <gdk/wayland/gdkwayland.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <utility>

namespace peach::linux_host {
namespace {

constexpr uint32_t touchPointer = 2;

struct RasterImageLoad {
  peach_resource id;
  std::unique_ptr<GBytes, decltype(&g_bytes_unref)> encoded;
  std::shared_ptr<GdkTexture> texture;
};

void decodeRasterImage(gpointer data, gpointer) {
  std::unique_ptr<GTask, decltype(&g_object_unref)> task(G_TASK(data), g_object_unref);
  if (g_task_return_error_if_cancelled(task.get())) return;
  auto& load = *static_cast<RasterImageLoad*>(g_task_get_task_data(task.get()));
  auto* image = gdk_texture_new_from_bytes(load.encoded.get(), nullptr);
  load.encoded.reset();
  if (image) {
    constexpr auto format = GDK_MEMORY_R8G8B8A8_PREMULTIPLIED;
    const auto source = gdk_texture_get_format(image);
    if (source != GDK_MEMORY_R8G8B8 && source != GDK_MEMORY_B8G8R8 && source != format) {
      auto* downloader = gdk_texture_downloader_new(image);
      gdk_texture_downloader_set_format(downloader, format);
      gsize stride;
      auto* pixels = gdk_texture_downloader_download_bytes(downloader, &stride);
      auto* converted = gdk_memory_texture_new(gdk_texture_get_width(image), gdk_texture_get_height(image),
          format, pixels, stride);
      g_bytes_unref(pixels);
      gdk_texture_downloader_free(downloader);
      g_object_unref(image);
      image = converted;
    }
    load.texture.reset(image, g_object_unref);
  }
  g_task_return_boolean(task.get(), true);
}

struct InputLayer { GtkFixed parent; };
struct InputLayerClass { GtkFixedClass parent; };

G_DEFINE_TYPE(InputLayer, input_layer, GTK_TYPE_FIXED)

void input_layer_init(InputLayer*) {}

void input_layer_class_init(InputLayerClass* klass) {
  // a non-targetable parent also excludes its native input children.
  GTK_WIDGET_CLASS(klass)->contains = [](GtkWidget*, double, double) -> gboolean { return FALSE; };
}

struct CoreViewport {
  GtkWidget parent;
  GtkAdjustment* adjustments[2];
  GtkScrollablePolicy policies[2];
  GdkRectangle scroll;
};
struct CoreViewportClass { GtkWidgetClass parent; };

void scrollableInit(GtkScrollableInterface* scrollable) {
  // gtk owns the scrollbar. the rest of the canvas is outside the active scroll box.
  scrollable->get_border = [](GtkScrollable* widget, GtkBorder* border) -> gboolean {
    const auto& scroll = reinterpret_cast<CoreViewport*>(widget)->scroll;
    const GdkRectangle frame{0, 0, gtk_widget_get_width(GTK_WIDGET(widget)), gtk_widget_get_height(GTK_WIDGET(widget))};
    GdkRectangle visible{};
    if (!gdk_rectangle_intersect(&scroll, &frame, &visible)) return FALSE;
    border->left = visible.x;
    border->top = visible.y;
    border->right = frame.width - visible.x - visible.width;
    border->bottom = frame.height - visible.y - visible.height;
    return TRUE;
  };
}

G_DEFINE_TYPE_WITH_CODE(CoreViewport, core_viewport, GTK_TYPE_WIDGET,
    G_IMPLEMENT_INTERFACE(GTK_TYPE_SCROLLABLE, scrollableInit))

void core_viewport_init(CoreViewport*) {}

void core_viewport_class_init(CoreViewportClass* klass) {
  auto* object = G_OBJECT_CLASS(klass);
  object->get_property = [](GObject* object, guint property, GValue* value, GParamSpec*) {
    auto* viewport = reinterpret_cast<CoreViewport*>(object);
    if (property <= 2) g_value_set_object(value, viewport->adjustments[property - 1]);
    else g_value_set_enum(value, viewport->policies[property - 3]);
  };
  object->set_property = [](GObject* object, guint property, const GValue* value, GParamSpec* spec) {
    auto* viewport = reinterpret_cast<CoreViewport*>(object);
    if (property <= 2) {
      g_set_object(&viewport->adjustments[property - 1], GTK_ADJUSTMENT(g_value_get_object(value)));
    } else {
      viewport->policies[property - 3] = static_cast<GtkScrollablePolicy>(g_value_get_enum(value));
      g_object_notify_by_pspec(object, spec);
    }
  };
  const char* properties[] = {"hadjustment", "vadjustment", "hscroll-policy", "vscroll-policy"};
  for (guint index = 0; index < G_N_ELEMENTS(properties); ++index)
    g_object_class_override_property(object, index + 1, properties[index]);
  object->dispose = [](GObject* object) {
    auto* viewport = reinterpret_cast<CoreViewport*>(object);
    if (auto* child = gtk_widget_get_first_child(GTK_WIDGET(viewport))) gtk_widget_unparent(child);
    for (auto& adjustment : viewport->adjustments) g_clear_object(&adjustment);
    G_OBJECT_CLASS(core_viewport_parent_class)->dispose(object);
  };
  gtk_widget_class_set_layout_manager_type(GTK_WIDGET_CLASS(klass), GTK_TYPE_BIN_LAYOUT);
}

double now() { return g_get_monotonic_time() / 1000.0; }

}  // namespace

void DesktopApplication::updateSystemFonts() {
  char* name = nullptr;
  g_object_get(gtk_settings_get_default(), "gtk-font-name", &name, nullptr);
  auto* description = pango_font_description_from_string(name && *name ? name : "Sans");
  const char* family = pango_font_description_get_family(description);
  peach_core_impl::painterUseLinuxFonts(core_, SkFontMgr_New_FontConfig(
      FcConfigReference(FcConfigGetCurrent()), SkFontScanner_Make_FreeType()), family ? family : "Sans");
  pango_font_description_free(description);
  g_free(name);
  for (auto& [id, desktop] : surfaces_) {
    desktop->controls.systemFontChanged();
    desktop->requestFrame();
  }
}

DesktopApplication::~DesktopApplication() { close(); }

bool DesktopApplication::open(const char* id, const char* title) {
  if (app_ || !g_application_id_is_valid(id)) return false;
  gdk_set_allowed_backends("wayland");
  if (!gtk_init_check()) {
    std::fputs("GTK could not connect to the Wayland session\n", stderr);
    return false;
  }
  g_set_application_name(title);
  app_ = adw_application_new(id, G_APPLICATION_DEFAULT_FLAGS);
  GError* error = nullptr;
  if (!g_application_register(G_APPLICATION(app_), nullptr, &error)) {
    std::fprintf(stderr, "GTK application registration: %s\n", error->message);
    g_error_free(error);
    return false;
  }
  if (remote()) {
    g_application_activate(G_APPLICATION(app_));
    return true;
  }
  auto* display = gdk_display_get_default();
  if (!wayland_.open(display)) return false;
  style_ = gtk_css_provider_new();
  gtk_css_provider_load_from_string(style_,
      "window.one-core-window, window.one-core-window toolbarview { background: transparent; }"
      // the core's vulkan subsurface is square and paints over a rounded frame's corners
      "window.one-core-window { border-radius: 0; }"
      "window.one-core-window menubar { background-color: @headerbar_bg_color; color: @headerbar_fg_color; }"
      "window.one-core-window textview, window.one-core-window textview > text { background: transparent; }"
      // the core draws the field, so the entry keeps only its text inside the node frame.
      "window.one-core-window entry { background: transparent; min-height: 0; padding: 0; border: 0; box-shadow: none; outline: none; }"
      "window.one-core-window windowcontrols.one-window-controls { margin: 10px 8px; }"
      "popover.one-core-popover > contents { background: transparent; padding: 0; border: 0; box-shadow: none; }");
  gtk_style_context_add_provider_for_display(display, GTK_STYLE_PROVIDER(style_),
      GTK_STYLE_PROVIDER_PRIORITY_APPLICATION);
  g_signal_connect(app_, "activate", G_CALLBACK(+[](GApplication*, DesktopApplication* self) {
    if (self->activate) self->activate();
  }), this);
  peach_host_services services{};
  services.user = this;
  services.now_ms = [](void*) { return now(); };
  services.request_frame = [](void* self, peach_surface surface) {
    if (auto* desktop = static_cast<DesktopApplication*>(self)->find(surface))
      desktop->requestFrame();
  };
  services.load_resource = [](void* self, peach_resource id, const char* url, size_t length) {
    auto& app = *static_cast<DesktopApplication*>(self);
    if (app.resource) app.resource(id, {url, length});
  };
  if (peach_core_create(&services, &core_) != PEACH_OK) return false;
  updateSystemFonts();
  g_signal_connect_swapped(gtk_settings_get_default(), "notify::gtk-font-name",
      G_CALLBACK(+[](DesktopApplication* self) { self->updateSystemFonts(); }), this);
  peach_core_resource_canceller(core_, [](void* self, peach_resource id) {
    auto& app = *static_cast<DesktopApplication*>(self);
    if (app.resource) app.resource(id, "");
  }, this);
  peach_css_set_dom_capabilities(core_, PEACH_DOM_OPENS_LINKS);
  imageLoads_ = g_cancellable_new();
  imageDecoders_ = g_thread_pool_new_full(decodeRasterImage, nullptr, g_object_unref, 2, FALSE, nullptr);
  const peach_leaf_measurer leaves{this, [](void* user, peach_node node,
      double width, peach_measure_mode widthMode, double height, peach_measure_mode heightMode,
      double* measuredWidth, double* measuredHeight) -> peach_status {
    auto& app = *static_cast<DesktopApplication*>(user);
    const auto* desktop = app.find(app.core_->active->surface);
    if (!desktop) return PEACH_E_STALE_HANDLE;
    const double size = desktop->controls.intrinsicSize(node);
    *measuredWidth = peach::clampMeasure(size, width, widthMode);
    *measuredHeight = peach::clampMeasure(size, height, heightMode);
    return PEACH_OK;
  }};
  return peach_core_set_leaf_measurer(core_, &leaves) == PEACH_OK;
}

void DesktopApplication::close() {
  if (imageLoads_) g_cancellable_cancel(imageLoads_);
  if (imageDecoders_) g_thread_pool_free(std::exchange(imageDecoders_, nullptr), TRUE, TRUE);
  g_clear_object(&imageLoads_);
  if (core_) {
    g_signal_handlers_disconnect_by_data(gtk_settings_get_default(), this);
    peach_core_destroy(std::exchange(core_, nullptr));
  }
  if (style_) {
    gtk_style_context_remove_provider_for_display(gdk_display_get_default(), GTK_STYLE_PROVIDER(style_));
    g_clear_object(&style_);
  }
  wayland_.close();
  g_clear_object(&app_);
}

void DesktopApplication::resourceFrame() {
  for (const auto& [surface, desktop] : surfaces_) desktop->requestFrame();
}

void DesktopApplication::resourceReady(peach_resource id, std::span<const uint8_t> bytes) {
  if (!core_) return;
  auto status = peach_core_resource_ready(core_, id, bytes.data(), bytes.size());
  if (status == PEACH_E_INVALID && bytes.empty())
    status = peach_core_resource_size(core_, id, 0, 0, 0);
  if (status != PEACH_E_INVALID) {
    if (status == PEACH_OK) resourceFrame();
    return;
  }
  auto* task = g_task_new(nullptr, imageLoads_, +[](GObject*, GAsyncResult* done, gpointer user) {
    auto* task = G_TASK(done);
    // the task's cancellation token outlives the core.
    if (!g_task_propagate_boolean(task, nullptr)) return;
    auto& app = *static_cast<DesktopApplication*>(user);
    auto& image = *static_cast<RasterImageLoad*>(g_task_get_task_data(task));
    auto texture = std::move(image.texture);
    const uint32_t width = texture ? gdk_texture_get_width(texture.get()) : 0;
    const uint32_t height = texture ? gdk_texture_get_height(texture.get()) : 0;
    const auto status = !texture
        ? peach_core_resource_size(app.core_, image.id, 0, 0, 0)
        : peach_core_impl::resourceDecoded(app.core_, image.id, width, height,
              [texture = std::move(texture)](uint8_t* pixels, size_t stride) {
                auto* downloader = gdk_texture_downloader_new(texture.get());
                gdk_texture_downloader_set_format(downloader, GDK_MEMORY_R8G8B8A8_PREMULTIPLIED);
                gdk_texture_downloader_download_into(downloader, pixels, stride);
                gdk_texture_downloader_free(downloader);
              });
    if (status == PEACH_OK) app.resourceFrame();
  }, this);
  g_task_set_task_data(task, new RasterImageLoad{id, {g_bytes_new(bytes.data(), bytes.size()), g_bytes_unref}, {}},
      +[](gpointer data) { delete static_cast<RasterImageLoad*>(data); });
  g_thread_pool_push(imageDecoders_, task, nullptr);
}

Desktop* DesktopApplication::find(peach_surface surface) const {
  const auto found = surfaces_.find(surface);
  return found == surfaces_.end() ? nullptr : found->second;
}

void DesktopApplication::add(peach_surface surface, Desktop& desktop) {
  surfaces_.emplace(surface, &desktop);
}

void DesktopApplication::remove(peach_surface surface) {
  surfaces_.erase(surface);
  syncFrameClock();
}

void DesktopApplication::armFrame(bool armed) {
  frameArmed_ = armed;
  syncFrameClock();
}

void DesktopApplication::detachFrameClock(GtkWidget* canvas) {
  if (tickCanvas_ != canvas || !tick_) return;
  gtk_widget_remove_tick_callback(canvas, std::exchange(tick_, 0));
  tickCanvas_ = nullptr;
}

void DesktopApplication::disconnectRuntime() {
  if (tickCanvas_) detachFrameClock(tickCanvas_);
  frameArmed_ = false;
  runtime = nullptr;
}

void DesktopApplication::syncFrameClock() {
  if (tick_ || !frameArmed_ || !runtime) return;
  for (const auto& [surface, desktop] : surfaces_) {
    auto* canvas = desktop->mappedCanvas();
    if (!canvas) continue;
    tickCanvas_ = canvas;
    tick_ = gtk_widget_add_tick_callback(canvas, [](GtkWidget*, GdkFrameClock* clock,
        gpointer user) -> gboolean {
      auto& app = *static_cast<DesktopApplication*>(user);
      if (app.frameArmed_) {
        const gint64 time = gdk_frame_clock_get_frame_time(clock);
        gint64 refreshInterval = 0;
        gdk_frame_clock_get_refresh_info(clock, time, &refreshInterval, nullptr);
        app.runtime->frame(app.runtime->user, time / 1000.0, refreshInterval / 1000.0);
        // a kinetic adjustment can request the next frame later in this same update emission.
        return G_SOURCE_CONTINUE;
      }
      app.tick_ = 0;
      app.tickCanvas_ = nullptr;
      return G_SOURCE_REMOVE;
    }, this, nullptr);
    return;
  }
}

Desktop::~Desktop() { close(); }

bool Desktop::open(const char* title, const WindowStyle& style) {
  if (window_ || !app_.core()) return false;
  core_ = app_.core();
  commandPrefix_ = "one" + std::to_string(app_.takeActionGroup());
  const bool systemFrame = !style.decorated ||
      (app_.wayland().decorations() && !style.unified && !style.extendTitlebar);
  if (systemFrame) {
    window_ = GTK_WINDOW(gtk_application_window_new(app_.gtk()));
  } else {
    window_ = GTK_WINDOW(adw_application_window_new(app_.gtk()));
  }
  gtk_window_set_title(window_, title);
  const GActionEntry actions[] = {
      {"close", [](GSimpleAction*, GVariant*, gpointer window) {
        gtk_window_close(GTK_WINDOW(window));
      }},
  };
  g_action_map_add_action_entries(G_ACTION_MAP(window_), actions, G_N_ELEMENTS(actions), window_);
  const char* closeShortcut[] = {"<Control>w", nullptr};
  gtk_application_set_accels_for_action(app_.gtk(), "win.close", closeShortcut);
  g_signal_connect_swapped(window_, "notify::is-active", G_CALLBACK(+[](Desktop* self) {
    self->queueWindowUpdate();
  }), this);
  g_signal_connect_swapped(window_, "notify::visible", G_CALLBACK(+[](Desktop* self) {
    self->queueWindowUpdate();
  }), this);
  canvas_ = gtk_drawing_area_new();
  // wayland maps the toplevel only after gtk commits a parent buffer.
  gtk_drawing_area_set_draw_func(GTK_DRAWING_AREA(canvas_), [](GtkDrawingArea*, cairo_t* cairo,
      int, int, gpointer) {
    cairo_set_operator(cairo, CAIRO_OPERATOR_SOURCE);
    cairo_set_source_rgba(cairo, 0, 0, 0, 0);
    cairo_paint(cairo);
  }, nullptr, nullptr);
  gtk_widget_set_focusable(canvas_, TRUE);
  g_object_set_data(G_OBJECT(canvas_), "one-linux-desktop", this);
  gtk_widget_set_hexpand(canvas_, TRUE);
  gtk_widget_set_vexpand(canvas_, TRUE);
  auto* overlay = GTK_OVERLAY(gtk_overlay_new());
  gtk_overlay_set_child(overlay, canvas_);
  auto* fixed = GTK_WIDGET(g_object_new(input_layer_get_type(), nullptr));
  gtk_overlay_add_overlay(overlay, fixed);
  controls.attach(GTK_FIXED(fixed), canvas_);
  accessibility_.attach(GTK_FIXED(fixed), canvas_);

  // gtk owns the adjustments and kinetic motion while the core places the content.
  auto* viewport = GTK_WIDGET(g_object_new(core_viewport_get_type(), nullptr));
  gtk_widget_set_parent(GTK_WIDGET(overlay), viewport);
  scroller_ = GTK_SCROLLED_WINDOW(gtk_scrolled_window_new());
  gtk_scrolled_window_set_policy(scroller_, GTK_POLICY_EXTERNAL, GTK_POLICY_EXTERNAL);
  gtk_scrolled_window_set_overlay_scrolling(scroller_, TRUE);
  gtk_scrolled_window_set_child(scroller_, viewport);
  auto* horizontal = gtk_scrolled_window_get_hadjustment(scroller_);
  auto* vertical = gtk_scrolled_window_get_vadjustment(scroller_);
  const auto moved = +[](GtkAdjustment*, Desktop* self) {
    if (!self->scrollNode_) return;
    const double x = gtk_adjustment_get_value(gtk_scrolled_window_get_hadjustment(self->scroller_));
    const double y = gtk_adjustment_get_value(gtk_scrolled_window_get_vadjustment(self->scroller_));
    if (peach_scroll_report(self->core_, self->surface_, self->scrollNode_, PEACH_SCROLL_MOVED,
        x, y, 0, 0, now(), PEACH_SCROLL_PROGRAMMATIC) == PEACH_OK) self->requestFrame();
    else self->scrollNode_ = PEACH_NODE_NONE;
  };
  g_signal_connect(horizontal, "value-changed", G_CALLBACK(moved), this);
  g_signal_connect(vertical, "value-changed", G_CALLBACK(moved), this);

  gtk_widget_add_css_class(GTK_WIDGET(window_), "one-core-window");
  commandMenu_ = GTK_POPOVER_MENU_BAR(gtk_popover_menu_bar_new_from_model(nullptr));
  gtk_widget_set_visible(GTK_WIDGET(commandMenu_), FALSE);
  if (systemFrame) {
    auto* content = GTK_BOX(gtk_box_new(GTK_ORIENTATION_VERTICAL, 0));
    gtk_box_append(content, GTK_WIDGET(commandMenu_));
    gtk_widget_set_vexpand(GTK_WIDGET(scroller_), TRUE);
    gtk_box_append(content, GTK_WIDGET(scroller_));
    gtk_window_set_child(window_, GTK_WIDGET(content));
  } else {
    toolbar_ = ADW_TOOLBAR_VIEW(adw_toolbar_view_new());
    header_ = ADW_HEADER_BAR(adw_header_bar_new());
    adw_toolbar_view_add_top_bar(toolbar_, GTK_WIDGET(header_));
    adw_toolbar_view_add_top_bar(toolbar_, GTK_WIDGET(commandMenu_));
    adw_toolbar_view_set_content(toolbar_, GTK_WIDGET(scroller_));
    // a unified window hides the header bar and floats the window buttons over the page
    auto* frame = GTK_OVERLAY(gtk_overlay_new());
    gtk_overlay_set_child(frame, GTK_WIDGET(toolbar_));
    for (const auto side : {GTK_PACK_START, GTK_PACK_END}) {
      auto* controls = gtk_window_controls_new(side);
      gtk_widget_add_css_class(controls, "one-window-controls");
      gtk_widget_set_halign(controls, side == GTK_PACK_START ? GTK_ALIGN_START : GTK_ALIGN_END);
      gtk_widget_set_valign(controls, GTK_ALIGN_START);
      g_signal_connect_swapped(controls, "notify::empty", G_CALLBACK(+[](Desktop* self) {
        self->queueWindowUpdate();
      }), this);
      gtk_overlay_add_overlay(frame, controls);
      windowControls_.push_back(controls);
    }
    adw_application_window_set_content(ADW_APPLICATION_WINDOW(window_), GTK_WIDGET(frame));
  }

  configure(style);
  installInput();

  g_signal_connect(window_, "close-request", G_CALLBACK(+[](GtkWindow*, Desktop* self) -> gboolean {
    if (self->closeRequest && self->closeRequest()) return TRUE;
    self->running_ = false;
    self->target_.close();
    gtk_widget_set_visible(GTK_WIDGET(self->window_), FALSE);
    return TRUE;
  }), this);
  const auto changed = G_CALLBACK(+[](Desktop* self) { self->queueWindowUpdate(); });
  g_signal_connect_swapped(gtk_widget_get_settings(canvas_), "notify::gtk-enable-animations", changed, this);
  for (const auto* signal : {"notify::dark", "notify::high-contrast"})
    g_signal_connect_swapped(adw_style_manager_get_default(), signal, changed, this);
  g_signal_connect_swapped(canvas_, "resize", changed, this);
  g_signal_connect(canvas_, "map", G_CALLBACK(+[](GtkWidget*, Desktop* self) {
    if (!self->mount()) {
      std::fputs("GTK could not mount the core Vulkan surface\n", stderr);
      self->running_ = false;
      return;
    }
    gtk_widget_grab_focus(self->canvas_);
    self->queueWindowUpdate();
  }), this);
  g_signal_connect_after(canvas_, "unmap", G_CALLBACK(+[](GtkWidget* canvas, Desktop* self) {
    self->app_.detachFrameClock(canvas);
    self->app_.syncFrameClock();
    self->target_.unmap();
    for (auto& entry : self->shaders_) entry.second.pass.dirty = true;
  }), this);
  running_ = true;
  present();
  return true;
}

void Desktop::present() {
  if (presentSource_) return;
  // mapping probes vulkan capabilities, which can read the wayland connection.
  presentSource_ = g_idle_add_full(G_PRIORITY_DEFAULT_IDLE, [](gpointer data) -> gboolean {
    auto& desktop = *static_cast<Desktop*>(data);
    desktop.presentSource_ = 0;
    gtk_window_present(desktop.window_);
    return G_SOURCE_REMOVE;
  }, this, nullptr);
}

void Desktop::setTitle(const char* title) {
  gtk_window_set_title(window_, title);
  if (headerTitle_) adw_window_title_set_title(headerTitle_, title);
}

void Desktop::setSubtitle(const char* subtitle) {
  if (!header_) return;
  if (!headerTitle_) {
    const auto* title = gtk_window_get_title(window_);
    headerTitle_ = ADW_WINDOW_TITLE(adw_window_title_new(title ? title : "", subtitle));
    adw_header_bar_set_title_widget(header_, GTK_WIDGET(headerTitle_));
  } else {
    adw_window_title_set_subtitle(headerTitle_, subtitle);
  }
}

void Desktop::setAppearance(std::optional<bool> dark) {
  appearance_ = dark;
  queueWindowUpdate();
}

void Desktop::configure(const WindowStyle& style) {
  if (header_) {
    gtk_widget_set_visible(GTK_WIDGET(header_), !style.unified);
    adw_toolbar_view_set_extend_content_to_top_edge(toolbar_, style.extendTitlebar);
    for (auto* controls : windowControls_) gtk_widget_set_visible(controls, style.unified);
  }
  gtk_window_set_default_size(window_, style.width, style.height);
  gtk_widget_set_size_request(GTK_WIDGET(window_), style.minWidth, style.minHeight);
  gtk_window_set_resizable(window_, style.resizable);
  gtk_window_set_decorated(window_, style.decorated);
  gtk_window_set_transient_for(window_, style.owner);
  gtk_window_set_modal(window_, style.modal);
  queueWindowUpdate();
}

void Desktop::setCommands(const std::vector<Command>& commands,
    const std::vector<CommandMenu>& menus, bool structure) {
  if (!running_) return;
  auto actionName = [](size_t index) { return "command" + std::to_string(index); };
  if (!structure && commandActions_ && commandCount_ == commands.size()) {
    std::vector<GSimpleAction*> entries;
    for (size_t index = 0; index < commands.size(); ++index) {
      auto* action = g_action_map_lookup_action(G_ACTION_MAP(commandActions_), actionName(index).c_str());
      if ((g_action_get_state_type(action) != nullptr) != commands[index].checked.has_value()) break;
      entries.push_back(G_SIMPLE_ACTION(action));
    }
    if (entries.size() == commands.size()) {
      for (size_t index = 0; index < entries.size(); ++index) {
        g_simple_action_set_enabled(entries[index], commands[index].enabled);
        if (const auto checked = commands[index].checked)
          g_simple_action_set_state(entries[index], g_variant_new_boolean(*checked));
      }
      return;
    }
  }
  const bool updateMenu = structure || !commandActions_;
  const char* empty[] = {nullptr};
  for (size_t index = 0; index < commandCount_; ++index) {
    const auto action = commandPrefix_ + "." + actionName(index);
    gtk_application_set_accels_for_action(app_.gtk(), action.c_str(), empty);
  }
  commandCount_ = commands.size();
  auto* actions = g_simple_action_group_new();
  std::unordered_map<std::string, std::pair<std::string, std::string>> labels;
  for (size_t index = 0; index < commands.size(); ++index) {
    const auto& entry = commands[index];
    const auto name = actionName(index);
    const auto detailed = commandPrefix_ + "." + name;
    auto* action = entry.checked.has_value()
        ? g_simple_action_new_stateful(name.c_str(), nullptr, g_variant_new_boolean(*entry.checked))
        : g_simple_action_new(name.c_str(), nullptr);
    g_simple_action_set_enabled(action, entry.enabled);
    g_object_set_data_full(G_OBJECT(action), "one-command", g_strdup(entry.id.c_str()), g_free);
    g_signal_connect(action, "activate", G_CALLBACK(+[](GSimpleAction* action, GVariant*, gpointer data) {
      auto& desktop = *static_cast<Desktop*>(data);
      if (desktop.command) desktop.command(static_cast<const char*>(
          g_object_get_data(G_OBJECT(action), "one-command")));
    }), this);
    g_action_map_add_action(G_ACTION_MAP(actions), G_ACTION(action));
    g_object_unref(action);
    labels.emplace(entry.id, std::pair{entry.label, detailed});
    if (entry.key.empty()) continue;
    const auto modifiers = static_cast<GdkModifierType>(
        (entry.modifiers & 1 ? GDK_SHIFT_MASK : 0) | (entry.modifiers & 2 ? GDK_CONTROL_MASK : 0) |
        (entry.modifiers & 4 ? GDK_ALT_MASK : 0) | (entry.modifiers & 8 ? GDK_SUPER_MASK : 0));
    static const std::unordered_map<std::string_view, const char*> special{
      {"arrowup", "Up"}, {"arrowdown", "Down"}, {"arrowleft", "Left"}, {"arrowright", "Right"},
      {"pageup", "Page_Up"}, {"pagedown", "Page_Down"}, {"enter", "Return"},
      {"backspace", "BackSpace"},
    };
    auto keyName = entry.key;
    const auto mapped = special.find(keyName);
    if (mapped != special.end()) keyName = mapped->second;
    else if (keyName.size() > 1) keyName.front() = g_ascii_toupper(keyName.front());
    const guint key = keyName.size() == 1
        ? gdk_unicode_to_keyval(static_cast<unsigned char>(keyName.front()))
        : gdk_keyval_from_name(keyName.c_str());
    if (key == GDK_KEY_VoidSymbol) continue;
    auto* accelerator = gtk_accelerator_name(key, modifiers);
    const char* shortcuts[] = {accelerator, nullptr};
    gtk_application_set_accels_for_action(app_.gtk(), detailed.c_str(), shortcuts);
    g_free(accelerator);
  }
  gtk_widget_insert_action_group(GTK_WIDGET(window_), commandPrefix_.c_str(), G_ACTION_GROUP(actions));
  g_clear_object(&commandActions_);
  commandActions_ = actions;
  if (!updateMenu) return;
  auto* model = g_menu_new();
  for (const auto& menu : menus) {
    auto* group = g_menu_new();
    auto* section = g_menu_new();
    for (const auto& id : menu.items) {
      if (id == "-") {
        if (!g_menu_model_get_n_items(G_MENU_MODEL(section))) continue;
        g_menu_append_section(group, nullptr, G_MENU_MODEL(section));
        g_object_unref(section);
        section = g_menu_new();
      } else if (const auto label = labels.find(id); label != labels.end()) {
        g_menu_append(section, label->second.first.c_str(), label->second.second.c_str());
      }
    }
    if (g_menu_model_get_n_items(G_MENU_MODEL(section)))
      g_menu_append_section(group, nullptr, G_MENU_MODEL(section));
    if (g_menu_model_get_n_items(G_MENU_MODEL(group)))
      g_menu_append_submenu(model, menu.label.c_str(), G_MENU_MODEL(group));
    g_object_unref(section);
    g_object_unref(group);
  }
  gtk_popover_menu_bar_set_menu_model(commandMenu_, G_MENU_MODEL(model));
  gtk_widget_set_visible(GTK_WIDGET(commandMenu_), g_menu_model_get_n_items(G_MENU_MODEL(model)) > 0);
  g_object_unref(model);
}

bool Desktop::commandRole(std::string_view role, bool perform) {
  if (!window_) return false;
  if (role == "close" || role == "quit") {
    if (perform) gtk_window_close(window_);
  } else if (role == "minimize") {
    if (perform) gtk_window_minimize(window_);
  } else if (role == "zoom") {
    if (perform) {
      if (gtk_window_is_maximized(window_)) gtk_window_unmaximize(window_);
      else gtk_window_maximize(window_);
    }
  } else if (role == "toggleFullScreen") {
    if (perform) {
      if (gtk_window_is_fullscreen(window_)) gtk_window_unfullscreen(window_);
      else gtk_window_fullscreen(window_);
    }
  } else if (role == "bringAllToFront") {
    if (perform) present();
  } else {
    static const std::unordered_map<std::string_view, const char*> editActions{
      {"undo", "text.undo"}, {"redo", "text.redo"}, {"cut", "clipboard.cut"},
      {"copy", "clipboard.copy"}, {"paste", "clipboard.paste"},
      {"pasteAndMatchStyle", "clipboard.paste"}, {"delete", "selection.delete"},
      {"selectAll", "selection.select-all"},
    };
    const auto action = editActions.find(role);
    if (action == editActions.end()) return false;
    auto* focus = gtk_window_get_focus(window_);
    if (GTK_IS_ENTRY(focus))
      focus = GTK_WIDGET(gtk_editable_get_delegate(GTK_EDITABLE(focus)));
    const bool multiline = GTK_IS_TEXT_VIEW(focus);
    if (!multiline && !GTK_IS_TEXT(focus)) return false;
    auto* buffer = multiline ? gtk_text_view_get_buffer(GTK_TEXT_VIEW(focus)) : nullptr;
    const bool editable = multiline ? gtk_text_view_get_editable(GTK_TEXT_VIEW(focus))
        : gtk_editable_get_editable(GTK_EDITABLE(focus));
    const bool secure = !multiline && !gtk_text_get_visibility(GTK_TEXT(focus));
    const bool selection = multiline ? gtk_text_buffer_get_has_selection(buffer)
        : gtk_editable_get_selection_bounds(GTK_EDITABLE(focus), nullptr, nullptr);
    bool enabled = editable;
    if (role == "copy") enabled = selection && !secure;
    else if (role == "cut") enabled = editable && selection && !secure;
    else if (role == "delete") enabled = editable && selection;
    else if (role == "selectAll") enabled = true;
    else if (role == "undo" || role == "redo")
      enabled = editable && !secure && (multiline
          ? (role == "undo" ? gtk_text_buffer_get_can_undo(buffer) : gtk_text_buffer_get_can_redo(buffer))
          : gtk_editable_get_enable_undo(GTK_EDITABLE(focus)));
    return enabled && (!perform || gtk_widget_activate_action(focus, action->second, nullptr));
  }
  return true;
}

bool Desktop::mount() {
  if (!target_.open(canvas_, app_.wayland())) return false;
  auto* gdkSurface = gtk_native_get_surface(GTK_NATIVE(window_));
  g_signal_handlers_disconnect_by_data(gdkSurface, canvas_);
  const auto changed = +[](GdkSurface*, gpointer,
      GtkWidget* canvas) {
    auto* desktop = static_cast<Desktop*>(g_object_get_data(G_OBJECT(canvas), "one-linux-desktop"));
    desktop->queueWindowUpdate();
  };
  for (const auto* signal : {"notify::scale", "notify::state", "enter-monitor", "leave-monitor"})
    g_signal_connect_object(gdkSurface, signal, G_CALLBACK(changed), canvas_, G_CONNECT_DEFAULT);
  return !surface_ || target_.attach(core_, surface_);
}

void Desktop::close() {
  running_ = false;
  hover_.reset();
  nextDue_ = NAN;
  needsPaint_ = false;
  g_clear_handle_id(&presentSource_, g_source_remove);
  g_clear_handle_id(&windowUpdateSource_, g_source_remove);
  g_clear_handle_id(&accessibilitySource_, g_source_remove);
  g_main_context_wakeup(g_main_context_default());
  if (window_) {
    g_signal_handlers_disconnect_by_data(gtk_widget_get_settings(canvas_), this);
    g_signal_handlers_disconnect_by_data(adw_style_manager_get_default(), this);
    app_.detachFrameClock(canvas_);
    presentations_.clear();
    retiredPresentations_.clear();
    shaders_.clear();
    target_.close();
    accessibility_.detach();
    controls.detach();
    gtk_window_destroy(window_);
    windowControls_.clear();
    window_ = nullptr;
    canvas_ = nullptr;
    toolbar_ = nullptr;
    header_ = nullptr;
    headerTitle_ = nullptr;
    commandMenu_ = nullptr;
    const char* empty[] = {nullptr};
    for (size_t index = 0; index < commandCount_; ++index) {
      const auto action = commandPrefix_ + ".command" + std::to_string(index);
      gtk_application_set_accels_for_action(app_.gtk(), action.c_str(), empty);
    }
    g_clear_object(&commandActions_);
    commandCount_ = 0;
    scroller_ = nullptr;
    scrollNode_ = PEACH_NODE_NONE;
    scrollGesture_ = false;
  }
  heldWheels_.clear();
  if (surface_) {
    peach_surface_destroy(core_, surface_);
    app_.remove(surface_);
  }
  core_ = nullptr;
  surface_ = 0;
}

desktop::Metrics Desktop::metrics() const {
  auto* gdkSurface = gtk_native_get_surface(GTK_NATIVE(window_));
  auto* style = adw_style_manager_get_default();
  gboolean animations = TRUE;
  g_object_get(gtk_widget_get_settings(canvas_), "gtk-enable-animations", &animations, nullptr);
  return {double(gtk_widget_get_width(canvas_)), double(gtk_widget_get_height(canvas_)),
      gdk_surface_get_scale(gdkSurface), appearance_.value_or(adw_style_manager_get_dark(style)),
      !animations, bool(adw_style_manager_get_high_contrast(style))};
}

void Desktop::requestFrame() {
  needsPaint_ = true;
  app_.runtime->requestFrame(app_.runtime->user);
  app_.syncFrameClock();
}

void Desktop::queueWindowUpdate() {
  if (!running_ || windowUpdateSource_) return;
  windowUpdateSource_ = g_idle_add_full(G_PRIORITY_HIGH_IDLE, [](gpointer data) -> gboolean {
    auto& desktop = *static_cast<Desktop*>(data);
    desktop.windowUpdateSource_ = 0;
    desktop.updateWindow();
    return G_SOURCE_REMOVE;
  }, this, nullptr);
}

void Desktop::updateWindow() {
  if (!gtk_widget_get_mapped(canvas_)) return;
  const auto next = metrics();
  if (next.width <= 0 || next.height <= 0) return;
  const bool initial = !surface_;
  const bool changed = initial || device_ != next;
  if (changed && device_.apply(core_, surface_, next) != PEACH_OK) {
    running_ = false;
    return;
  }
  if (initial) {
    app_.add(surface_, *this);
    if (peach_scroll_host(core_, surface_, PEACH_SCROLL_HOST_PLATFORM) != PEACH_OK ||
        !target_.attach(core_, surface_)) {
      running_ = false;
      return;
    }
  }
  reportTitlebarArea();
  if (windowChanged) windowChanged(device_, changed);
  requestFrame();
}

double Desktop::advance(double time) {
  if (!mappedCanvas() || !surface_ || !frame ||
      (!std::exchange(needsPaint_, false) && std::isnan(nextDue_))) return NAN;
  if (!target_.resize(canvas_, int(device_.width), int(device_.height), device_.scale)) return NAN;
  frame(time);
  nextDue_ = NAN;
  if (running_) {
    peach_mount_next_frame(core_, surface_, time, &nextDue_);
    if (target_.rippling()) nextDue_ = time;
  }
  return nextDue_;
}

void Desktop::reportTitlebarArea() {
  peach_rect area{};
  double start = 0, end = device_.width, bottom = 0;
  for (auto* controls : windowControls_) {
    graphene_rect_t bounds;
    if (!gtk_widget_get_visible(controls) || gtk_window_controls_get_empty(GTK_WINDOW_CONTROLS(controls)) ||
        !gtk_widget_compute_bounds(controls, canvas_, &bounds)) continue;
    bottom = std::max(bottom, double(bounds.origin.y + bounds.size.height));
    if (gtk_window_controls_get_side(GTK_WINDOW_CONTROLS(controls)) == GTK_PACK_START)
      start = std::max(start, double(bounds.origin.x + bounds.size.width));
    else
      end = std::min(end, double(bounds.origin.x));
  }
  if (bottom > 0 && end > start) area = {start, 0, end - start, bottom};
  peach_css_titlebar_area(core_, surface_, &area);
}

void Desktop::skinRipple(const char* source, double duration) {
  if (!canvas_ || !surface_ || device_.reducedMotion) return;
  target_.skinRipple(core_, surface_, source, duration);
  requestFrame();
}

bool Desktop::softwareDevice() {
  wgpu::AdapterInfo adapter;
  target_.device().GetAdapterInfo(&adapter);
  return adapter.adapterType == wgpu::AdapterType::CPU;
}

void Desktop::configureIFrame(peach_node node, const std::string& html, const std::string& title) {
  // a software device has no hardware buffer to share with webkit
  controls.iframe(node, html, title, softwareDevice());
  requestFrame();
}

void Desktop::configureWebView(peach_node node, Controls::WebPage page) {
  controls.webView(node, std::move(page), softwareDevice());
  requestFrame();
}

bool Desktop::configureShader(peach_node node, const char* source, double size) {
  if (!target_.device() || !gpu::shaderUniformSize(size)) return false;
  shaders_[node].pass.configure(target_.device(), source, false, size_t(size), target_.format());
  return true;
}

void Desktop::shaderUniforms(peach_node node, std::span<const uint8_t> data) {
  const auto shader = shaders_.find(node);
  if (shader == shaders_.end()) return;
  shader->second.pass.write(target_.device(), data.data(), data.size());
}

void Desktop::canvasFrame(peach_node node, uint32_t width, uint32_t height, uint32_t stride,
                          std::span<const uint8_t> pixels, bool bgra, bool opaque) {
  uint32_t canvasWidth, canvasHeight;
  if (peach_node_canvas_size(core_, node, &canvasWidth, &canvasHeight) != PEACH_OK ||
      canvasWidth != width || canvasHeight != height || size_t(width) * 4 > stride ||
      size_t(stride) * height != pixels.size()) return;
  WGPUTexture raw = nullptr;
  if (peach_gpu_layer_acquire(core_, node, opaque ? PEACH_GPU_LAYER_OPAQUE : 0, &raw) != PEACH_OK) return;
  const wgpu::Texture texture(raw);
  if (bgra != (texture.GetFormat() == wgpu::TextureFormat::BGRA8Unorm)) {
    canvasPixels_.assign(pixels.begin(), pixels.end());
    for (uint32_t y = 0; y < height; ++y) {
      auto* row = canvasPixels_.data() + size_t(y) * stride;
      for (uint32_t x = 0; x < width; ++x) std::swap(row[size_t(x) * 4], row[size_t(x) * 4 + 2]);
    }
    pixels = canvasPixels_;
  }
  wgpu::TexelCopyTextureInfo destination;
  destination.texture = texture;
  wgpu::TexelCopyBufferLayout layout;
  layout.bytesPerRow = stride;
  const wgpu::Extent3D extent{width, height, 1};
  target_.device().GetQueue().WriteTexture(&destination, pixels.data(), pixels.size(), &layout, &extent);
  if (peach_gpu_layer_present(core_, node) == PEACH_OK) requestFrame();
}

peach_status Desktop::paint(double time) {
  for (auto it = shaders_.begin(); it != shaders_.end();) {
    auto& [node, shader] = *it;
    uint32_t width, height;
    const auto canvas = peach_node_canvas_size(core_, node, &width, &height);
    if (canvas == PEACH_E_STALE_HANDLE) {
      it = shaders_.erase(it);
      continue;
    }
    ++it;
    if (canvas != PEACH_OK || !width || !height || !shader.pass.ready ||
        (!shader.pass.dirty && shader.width == width && shader.height == height)) continue;
    WGPUTexture texture = nullptr;
    const auto status = peach_gpu_layer_acquire(core_, node, 0, &texture);
    if (status == PEACH_E_STATE) continue;
    if (status != PEACH_OK) return status;
    shader.pass.render(target_.device(), wgpu::Texture(texture));
    if (const auto presented = peach_gpu_layer_present(core_, node); presented != PEACH_OK) return presented;
    shader.width = width;
    shader.height = height;
  }
  bindPresentations();
  const auto status = peach_core_frame(core_, surface_, time);
  if (status != PEACH_OK) return status;
  if (scrollNode_) updateScrollbars(scrollNode_);
  const auto dialog = paintPresentations(time);
  controls.layout(core_, surface_, dialog, presentationContents());
  // the accessibility walk reads every mounted node; screen readers need no more than 10 Hz of it
  if (!accessibilitySource_)
    accessibilitySource_ = g_timeout_add(100, [](gpointer data) -> gboolean {
      auto& desktop = *static_cast<Desktop*>(data);
      desktop.accessibilitySource_ = 0;
      if (desktop.surface_) desktop.accessibility_.layout(desktop.core_, desktop.surface_, desktop.controls);
      return G_SOURCE_REMOVE;
    }, this);
  return target_.present(core_, surface_, time, 0, target_.rippling() && device_.reducedMotion);
}

// key state can change between a press, its release and the next frame's event drain.
static void pointerModifiers(peach_core* core, size_t before, GdkEvent* event) {
  if (!event) return;
  const auto state = gdk_event_get_modifier_state(event);
  const uint32_t modifiers = (state & GDK_SHIFT_MASK ? PEACH_KEY_SHIFT : 0) |
      (state & GDK_CONTROL_MASK ? PEACH_KEY_CONTROL : 0) |
      (state & GDK_ALT_MASK ? PEACH_KEY_ALT : 0) |
      (state & GDK_SUPER_MASK ? PEACH_KEY_META : 0);
  if (!modifiers) return;
  for (size_t i = before; i < core->events.size(); ++i) {
    auto& record = core->events[i];
    if (record.type == PEACH_EVENT_TOUCH) record.data.touch.modifiers = modifiers;
    if (record.type == PEACH_EVENT_GESTURE)
      record.data.gesture.pointer_inside |= modifiers << PEACH_GESTURE_MODIFIERS_SHIFT;
  }
}

void Desktop::pointer(peach_pointer_phase phase, double x, double y, uint32_t id,
    GdkEvent* event, peach_node root) {
  if (!surface_) return;
  if (!root) root = dialogAt(x, y);
  const peach_pointer_point point{id, 0, x, y};
  const size_t before = core_->events.size();
  peach_mount_input_pointers_in_root(core_, surface_, root, phase, &point, 1, now());
  pointerModifiers(core_, before, event);
  requestFrame();
}

bool Desktop::tap(double x, double y) {
  if (!hasPresented() || !mappedCanvas() || !(x >= 0 && y >= 0 && x < device_.width && y < device_.height))
    return false;
  pointer(PEACH_POINTER_DOWN, x, y);
  pointer(PEACH_POINTER_UP, x, y);
  return true;
}

void Desktop::installInput() {
  auto* outside = gtk_event_controller_legacy_new();
  gtk_event_controller_set_propagation_phase(outside, GTK_PHASE_CAPTURE);
  g_signal_connect(outside, "event", G_CALLBACK(+[](GtkEventControllerLegacy*, GdkEvent* event,
      Desktop* self) -> gboolean {
    const auto type = gdk_event_get_event_type(event);
    if ((type == GDK_BUTTON_PRESS || type == GDK_TOUCH_BEGIN) &&
        gdk_event_get_surface(event) == gtk_native_get_surface(GTK_NATIVE(self->window_)) &&
        self->dismissTopPresentation(true)) return GDK_EVENT_STOP;
    self->touchScroll(event);
    return GDK_EVENT_PROPAGATE;
  }), this);
  gtk_widget_add_controller(GTK_WIDGET(window_), outside);

  auto* click = gtk_gesture_click_new();
  gtk_gesture_single_set_button(GTK_GESTURE_SINGLE(click), GDK_BUTTON_PRIMARY);
  g_signal_connect(click, "pressed", G_CALLBACK(+[](GtkGestureClick* click, int presses, double x, double y,
      Desktop* self) {
    auto* event = gtk_event_controller_get_current_event(GTK_EVENT_CONTROLLER(click));
    if (self->surface_ &&
        peach_mount_app_region_at(self->core_, self->surface_, x, y) == PEACH_ENUM_appRegion_drag) {
      auto* window = gtk_native_get_surface(GTK_NATIVE(self->window_));
      double surfaceX;
      double surfaceY;
      if (event && GDK_IS_TOPLEVEL(window) && gdk_event_get_position(event, &surfaceX, &surfaceY)) {
        gtk_gesture_set_state(GTK_GESTURE(click), GTK_EVENT_SEQUENCE_CLAIMED);
        // a title bar's double click maximizes, as gtk's own header bar does
        if (presses == 2) {
          self->commandRole("zoom", true);
          return;
        }
        gdk_toplevel_begin_move(GDK_TOPLEVEL(window), gdk_event_get_device(event),
            GDK_BUTTON_PRIMARY, surfaceX, surfaceY, gdk_event_get_time(event));
        return;
      }
    }
    if (event && gdk_event_get_event_type(event) == GDK_TOUCH_BEGIN) return;
    self->pressed_ = true;
    self->pointer(PEACH_POINTER_DOWN, x, y, 1, event);
    gtk_widget_grab_focus(self->canvas_);
  }), this);
  g_signal_connect(click, "released", G_CALLBACK(+[](GtkGestureClick* click, int, double x, double y,
      Desktop* self) {
    auto* event = gtk_event_controller_get_current_event(GTK_EVENT_CONTROLLER(click));
    if (event && gdk_event_get_event_type(event) == GDK_TOUCH_END) return;
    if (!self->pressed_) return;
    self->pressed_ = false;
    self->pointer(PEACH_POINTER_UP, x, y, 1, event);
  }), this);
  g_signal_connect(click, "cancel", G_CALLBACK(+[](GtkGesture*, GdkEventSequence* sequence, Desktop* self) {
    if (sequence || !self->pressed_) return;
    self->pressed_ = false;
    self->pointer(PEACH_POINTER_CANCEL, self->x_, self->y_);
  }), this);
  gtk_widget_add_controller(canvas_, GTK_EVENT_CONTROLLER(click));

  auto* context = gtk_gesture_click_new();
  gtk_gesture_single_set_button(GTK_GESTURE_SINGLE(context), GDK_BUTTON_SECONDARY);
  g_signal_connect(context, "pressed", G_CALLBACK(+[](GtkGestureClick*, int, double x, double y, Desktop* self) {
    peach_mount_context_menu(self->core_, self->surface_, self->dialogAt(x, y), x, y, now());
  }), this);
  gtk_widget_add_controller(canvas_, GTK_EVENT_CONTROLLER(context));

  auto* motion = gtk_event_controller_motion_new();
  const auto move = +[](GtkEventControllerMotion* controller, double x, double y,
      Desktop* self) {
    self->x_ = x;
    self->y_ = y;
    if (self->pressed_) self->pointer(PEACH_POINTER_MOVE, x, y, 1,
        gtk_event_controller_get_current_event(GTK_EVENT_CONTROLLER(controller)));
    else self->hover(controller, x, y);
  };
  g_signal_connect(motion, "enter", G_CALLBACK(move), this);
  g_signal_connect(motion, "motion", G_CALLBACK(move), this);
  g_signal_connect(motion, "leave", G_CALLBACK(+[](GtkEventControllerMotion* motion, Desktop* self) {
    self->leave(gtk_event_controller_get_widget(GTK_EVENT_CONTROLLER(motion)));
  }), this);
  gtk_widget_add_controller(canvas_, motion);

  auto* keyboard = gtk_event_controller_key_new();
  gtk_event_controller_set_propagation_phase(keyboard, GTK_PHASE_CAPTURE);
  g_signal_connect(keyboard, "key-pressed", G_CALLBACK(+[](GtkEventControllerKey* controller, guint value,
      guint code, GdkModifierType mask, Desktop* self) -> gboolean {
    auto* surface = gdk_event_get_surface(gtk_event_controller_get_current_event(GTK_EVENT_CONTROLLER(controller)));
    if (surface != gtk_native_get_surface(GTK_NATIVE(self->window_)) ||
        self->controls.iframeOwnsFocus()) return FALSE;
    if (value == GDK_KEY_Escape && self->dismissTopPresentation(false)) return TRUE;
    return self->key && self->key(true, value, code, mask);
  }), this);
  g_signal_connect(keyboard, "key-released", G_CALLBACK(+[](GtkEventControllerKey* controller, guint value,
      guint code, GdkModifierType mask, Desktop* self) {
    auto* surface = gdk_event_get_surface(gtk_event_controller_get_current_event(GTK_EVENT_CONTROLLER(controller)));
    if (surface == gtk_native_get_surface(GTK_NATIVE(self->window_)) &&
        !self->controls.iframeOwnsFocus() && self->key)
      self->key(false, value, code, mask);
  }), this);
  gtk_widget_add_controller(GTK_WIDGET(window_), keyboard);

  auto* scrollTarget = gtk_event_controller_legacy_new();
  gtk_event_controller_set_propagation_phase(scrollTarget, GTK_PHASE_CAPTURE);
  g_signal_connect(scrollTarget, "event", G_CALLBACK(+[](GtkEventControllerLegacy*,
      GdkEvent* event, Desktop* self) -> gboolean {
    graphene_point_t point;
    if (gdk_event_get_event_type(event) != GDK_SCROLL ||
        !canvasPoint(self->canvas_, event, &point)) return GDK_EVENT_PROPAGATE;
    if (self->wheel(event, point.x, point.y, self->dialogAt(point.x, point.y))) return GDK_EVENT_STOP;
    self->prepareScroll(event, point);
    return GDK_EVENT_PROPAGATE;
  }), this);
  gtk_widget_add_controller(GTK_WIDGET(window_), scrollTarget);
}

bool Desktop::canvasPoint(GtkWidget* canvas, GdkEvent* event, graphene_point_t* local) {
  double x, y, offsetX, offsetY;
  auto* native = gtk_widget_get_native(canvas);
  auto* surface = gtk_native_get_surface(native);
  if (gdk_event_get_surface(event) != surface) return false;
  auto* pointer = gdk_seat_get_pointer(gdk_event_get_seat(event));
  if (!pointer || !gdk_surface_get_device_position(surface, pointer, &x, &y, nullptr))
    return false;
  gtk_native_get_surface_transform(native, &offsetX, &offsetY);
  const graphene_point_t point{float(x + offsetX), float(y + offsetY)};
  return gtk_widget_compute_point(GTK_WIDGET(native), canvas, &point, local);
}

std::optional<graphene_point_t> Desktop::inputOrigin() const {
  auto* native = gtk_widget_get_native(canvas_);
  const graphene_point_t origin{};
  graphene_point_t point;
  if (!gtk_widget_compute_point(canvas_, GTK_WIDGET(native), &origin, &point))
    return std::nullopt;
  double x, y;
  gtk_native_get_surface_transform(native, &x, &y);
  point.x -= x;
  point.y -= y;
  return point;
}

void Desktop::hover(GtkEventControllerMotion* controller, double x, double y, peach_node root) {
  if (!surface_) return;
  auto* motion = GTK_EVENT_CONTROLLER(controller);
  auto* canvas = gtk_event_controller_get_widget(motion);
  auto* event = gtk_event_controller_get_current_event(motion);
  if (!root) root = dialogAt(x, y);
  const auto target = peach_mount_hit_test_in_root(core_, surface_, root, x, y);
  const bool sameTarget = hover_ && hover_->target == target && hover_->canvas == canvas;
  // gtk can synthesize motion after presenting a frame without moving the pointer.
  const bool synthetic = sameTarget && hover_->x == x && hover_->y == y && event &&
      gdk_event_get_event_type(event) == GDK_MOTION_NOTIFY &&
      gdk_event_get_time(event) == GDK_CURRENT_TIME;
  if (!synthetic) {
    const auto before = core_->events.size();
    peach_core_impl::hoverInput(core_, surface_, PEACH_HOVER_MOVE, 1, x, y, now(), target);
    pointerModifiers(core_, before, event);
  }
  const auto style = peach_css_generation(core_);
  if (!sameTarget || hover_->style != style) {
    char name[32]{};
    const auto size = peach_mount_cursor(core_, surface_, target, name, sizeof(name) - 1);
    const bool automatic = size == 0 || size >= sizeof(name) || std::string_view(name) == "auto";
    auto* cursor = gtk_widget_get_cursor(canvas);
    if (automatic ? cursor != nullptr : !cursor || g_strcmp0(gdk_cursor_get_name(cursor), name))
      gtk_widget_set_cursor_from_name(canvas, automatic ? nullptr : name);
  }
  if (!sameTarget && canvas == canvas_ && !root && !scrollNode_ && !touchScroll_ && !scrollGesture_) {
    aimScroll(x, y, false);
    if (!scrollNode_) aimScroll(x, y, true);
  }
  hover_ = Hover{x, y, target, style, canvas};
  if (!synthetic) requestFrame();
}

void Desktop::leave(GtkWidget* canvas) {
  if (!surface_ || !hover_ || hover_->canvas != canvas) return;
  peach_input_hover(core_, surface_, PEACH_HOVER_EXIT, 1, hover_->x, hover_->y, now());
  hover_.reset();
  requestFrame();
}

bool Desktop::wheel(GdkEvent* event, double x, double y, peach_node popover) {
  if (!surface_ || gdk_scroll_event_is_stop(event)) return false;
  double dx, dy;
  gdk_scroll_event_get_deltas(event, &dx, &dy);
  const auto direction = gdk_scroll_event_get_direction(event);
  if (direction != GDK_SCROLL_SMOOTH) {
    dx = direction == GDK_SCROLL_LEFT ? -1 : direction == GDK_SCROLL_RIGHT ? 1 : 0;
    dy = direction == GDK_SCROLL_UP ? -1 : direction == GDK_SCROLL_DOWN ? 1 : 0;
  }
  // chromium's ui::MouseWheelEvent::kWheelDelta on linux
  const double unit = gdk_scroll_event_get_unit(event) == GDK_SCROLL_UNIT_SURFACE ? 1 : 53;
  const auto modifiers = gdk_event_get_modifier_state(event);
  const bool zoom = dy && (modifiers & GDK_CONTROL_MASK);
  if (!zoom && (modifiers & GDK_SHIFT_MASK)) std::swap(dx, dy);
  const HeldWheel input{x, y, dx * unit, dy * unit, popover};
  uint32_t held = zoom ? PEACH_WHEEL_PINCH_DELTA_FLAG : 0u;
  const auto result = peach_core_impl::wheelInput(core_, surface_, popover, x, y, input.dx, input.dy, now(), &held);
  if (result == PEACH_WHEEL_HELD) heldWheels_[held] = input;
  else if (popover && result == PEACH_WHEEL_PASSED) applyWheel(input);
  requestFrame();
  return result != PEACH_WHEEL_PASSED || popover;
}

void Desktop::resolveWheel(uint32_t held, bool prevented) {
  const auto found = heldWheels_.find(held);
  if (found == heldWheels_.end()) return;
  const auto wheel = found->second;
  heldWheels_.erase(found);
  if (peach_input_wheel_resolve(core_, surface_, held, prevented) != PEACH_WHEEL_PASSED) return;
  applyWheel(wheel);
}

void Desktop::applyWheel(const HeldWheel& wheel) {
  const bool horizontal = std::abs(wheel.dx) > std::abs(wheel.dy);
  const double delta = horizontal ? wheel.dx : wheel.dy;
  if (wheel.popover) {
    double offset = 0, page = 0, extent = 0;
    const auto node = peach_core_impl::scrollAt(core_, surface_, wheel.popover, wheel.x, wheel.y,
        horizontal, &offset, &page, &extent);
    peach_element_geometry geometry{};
    if (!node || peach_node_read_geometry(core_, node, &geometry) != PEACH_OK) return;
    const double next = std::clamp(offset + delta, 0.0, extent - page);
    peach_scroll_report(core_, surface_, node, PEACH_SCROLL_MOVED,
        horizontal ? next : geometry.scroll_left, horizontal ? geometry.scroll_top : next,
        0, 0, now(), PEACH_SCROLL_USER);
    return;
  }
  aimScroll(wheel.x, wheel.y, horizontal);
  if (!scrollNode_) return;
  auto* axis = horizontal ? gtk_scrolled_window_get_hadjustment(scroller_)
                          : gtk_scrolled_window_get_vadjustment(scroller_);
  gtk_adjustment_set_value(axis, gtk_adjustment_get_value(axis) + delta);
}

void Desktop::touchScroll(GdkEvent* event) {
  const auto type = gdk_event_get_event_type(event);
  if (!surface_ || (type != GDK_TOUCH_BEGIN && type != GDK_TOUCH_UPDATE &&
      type != GDK_TOUCH_END && type != GDK_TOUCH_CANCEL) ||
      gdk_event_get_surface(event) != gtk_native_get_surface(GTK_NATIVE(window_))) return;
  auto* sequence = gdk_event_get_event_sequence(event);
  if (type == GDK_TOUCH_BEGIN ? touchScroll_.has_value()
      : !touchScroll_ || touchScroll_->sequence != sequence) return;

  double x, y;
  const auto origin = inputOrigin();
  const bool positioned = origin && gdk_event_get_position(event, &x, &y);
  if (type == GDK_TOUCH_BEGIN) {
    if (!positioned) return;
    const graphene_point_t start{float(x - origin->x), float(y - origin->y)};
    auto* viewport = gtk_scrolled_window_get_child(scroller_);
    graphene_point_t point;
    if (!gtk_widget_compute_point(canvas_, viewport, &start, &point)) return;
    auto* target = gtk_widget_pick(viewport, point.x, point.y, GTK_PICK_DEFAULT);
    if (!target) return;
    const bool canvas = target == canvas_ &&
        peach_mount_app_region_at(core_, surface_, start.x, start.y) != PEACH_ENUM_appRegion_drag;
    touchScroll_ = TouchScroll{sequence, start, start, canvas, !canvas};
    gtk_scrolled_window_set_kinetic_scrolling(scroller_, canvas);
    if (!canvas) return;
    pointer(PEACH_POINTER_DOWN, start.x, start.y, touchPointer);
    gtk_widget_grab_focus(canvas_);
    scrollNode_ = PEACH_NODE_NONE;
    // gtk takes its starting offsets before the first motion determines the axis.
    for (const bool horizontal : {false, true}) {
      double offset = 0, page = 0, extent = 0;
      peach_mount_scroll_at(core_, surface_, start.x, start.y, horizontal, &offset, &page, &extent);
      auto* axis = horizontal ? gtk_scrolled_window_get_hadjustment(scroller_)
                              : gtk_scrolled_window_get_vadjustment(scroller_);
      gtk_adjustment_configure(axis, offset, 0, std::max(page, extent), 1, page * 0.9, page);
    }
    return;
  }
  auto& touch = *touchScroll_;
  if (positioned) touch.latest = {float(x - origin->x), float(y - origin->y)};
  const auto point = touch.latest;
  if (type != GDK_TOUCH_UPDATE) {
    const bool canvas = touch.canvas;
    touchScroll_.reset();
    gtk_scrolled_window_set_kinetic_scrolling(scroller_, TRUE);
    if (canvas) pointer(type == GDK_TOUCH_CANCEL ? PEACH_POINTER_CANCEL : PEACH_POINTER_UP,
        point.x, point.y, touchPointer);
    return;
  }
  if (!touch.canvas) return;
  const double dx = point.x - touch.start.x, dy = point.y - touch.start.y;
  if (!touch.decided && gtk_drag_check_threshold(GTK_WIDGET(scroller_), 0, 0,
      int(std::ceil(std::abs(dx))), int(std::ceil(std::abs(dy))))) {
    touch.decided = true;
    namespace action = peach::input::touch_action;
    const auto direction = action::pan_direction(dx, dy);
    const bool horizontal = (direction & action::kPanX) != 0;
    double offset, page, extent;
    const auto node = peach_mount_scroll_at(core_, surface_, touch.start.x, touch.start.y,
        horizontal, &offset, &page, &extent);
    const peach_core_impl::SurfaceScope scope(core_, surface_);
    const int slot = scope ? peach_core_impl::slotOf(core_, node) : -1;
    const bool towardEnd = (direction & (action::kPanRight | action::kPanDown)) != 0;
    if (slot < 0 || !core_->active->input->allows_scroll_pan(slot, direction,
        towardEnd ? offset < extent - page : offset > 0)) {
      gtk_scrolled_window_set_kinetic_scrolling(scroller_, FALSE);
    } else {
      auto* other = horizontal ? gtk_scrolled_window_get_vadjustment(scroller_)
                               : gtk_scrolled_window_get_hadjustment(scroller_);
      const auto* geometry = core_->table->doubles(slot);
      const double fixed = geometry[horizontal ? peach_scene::kScrollY : peach_scene::kScrollX];
      gtk_adjustment_configure(other, fixed, fixed, fixed, 0, 0, 0);
      scrollNode_ = node;
      updateScrollbars(node);
      core_->active->input->cancel_scroll_touches(slot, now(), touchPointer);
    }
  }
  pointer(PEACH_POINTER_MOVE, point.x, point.y, touchPointer);
}

void Desktop::prepareScroll(GdkEvent* event, const graphene_point_t& local) {
  if (!surface_) return;
  if (gdk_scroll_event_is_stop(event)) {
    scrollGesture_ = false;
    return;
  }
  const bool smooth = gdk_scroll_event_get_unit(event) == GDK_SCROLL_UNIT_SURFACE;
  if (smooth && scrollGesture_) return;
  scrollGesture_ = smooth;
  const auto direction = gdk_scroll_event_get_direction(event);
  double dx, dy;
  gdk_scroll_event_get_deltas(event, &dx, &dy);
  bool horizontal = direction == GDK_SCROLL_LEFT || direction == GDK_SCROLL_RIGHT ||
      (direction == GDK_SCROLL_SMOOTH && std::abs(dx) > std::abs(dy));
  if (gdk_event_get_modifier_state(event) & GDK_SHIFT_MASK) horizontal = !horizontal;
  aimScroll(local.x, local.y, horizontal);
}

void Desktop::aimScroll(double x, double y, bool horizontal) {
  double offset = 0, page = 0, extent = 0;
  const auto node = peach_mount_scroll_at(core_, surface_, x, y, horizontal, &offset, &page, &extent);
  scrollNode_ = PEACH_NODE_NONE;
  auto* xAxis = gtk_scrolled_window_get_hadjustment(scroller_);
  auto* yAxis = gtk_scrolled_window_get_vadjustment(scroller_);
  auto* active = horizontal ? xAxis : yAxis;
  gtk_adjustment_configure(horizontal ? yAxis : xAxis, 0, 0, 0, 0, 0, 0);
  gtk_adjustment_configure(active, offset, 0, std::max(page, extent), 1, page * 0.9, page);
  scrollNode_ = node;
  updateScrollbars(node);
}

void Desktop::updateScrollbars(peach_node node) {
  const peach_core_impl::SurfaceScope scope(core_, surface_);
  const int slot = scope ? peach_core_impl::slotOf(core_, node) : -1;
  if (slot < 0) scrollNode_ = PEACH_NODE_NONE;
  // empty while the box is hidden or fully clipped
  const auto rect = peach::measureControl(core_, surface_, node, PEACH_NODE_NONE)
      .value_or(peach_core_scene::ControlPlacement{}).clip;
  bool show = slot >= 0 && peach_core_impl::cssStyleScrollPresentation(core_, slot).showsIndicators &&
      rect.width > 0;
  auto* viewport = reinterpret_cast<CoreViewport*>(gtk_scrolled_window_get_child(scroller_));
  const GdkRectangle box{int(std::lround(rect.x)), int(std::lround(rect.y)),
      int(std::lround(rect.width)), int(std::lround(rect.height))};
  if (!gdk_rectangle_equal(&box, &viewport->scroll)) {
    viewport->scroll = box;
    gtk_widget_queue_allocate(GTK_WIDGET(scroller_));
  }
  if (slot >= 0) {
    // code can scroll the box and its content can change size. while they are set, the axes report no scroll
    scrollNode_ = PEACH_NODE_NONE;
    const auto* geometry = core_->table->doubles(slot);
    for (const bool horizontal : {false, true}) {
      auto* axis = horizontal ? gtk_scrolled_window_get_hadjustment(scroller_)
                              : gtk_scrolled_window_get_vadjustment(scroller_);
      const double offset = geometry[horizontal ? peach_scene::kScrollX : peach_scene::kScrollY];
      const bool aimed = gtk_adjustment_get_page_size(axis) > 0;
      const double page = aimed ? geometry[horizontal ? peach_scene::kWidth : peach_scene::kHeight] : 0;
      const double extent = aimed ? std::max(page, peach_core_impl::scrollContentExtent(core_, slot, horizontal)) : offset;
      if (std::abs(gtk_adjustment_get_value(axis) - offset) >= 1 ||
          std::abs(gtk_adjustment_get_upper(axis) - extent) >= 1)
        gtk_adjustment_configure(axis, offset, aimed ? 0 : offset, extent, aimed, page * 0.9, page);
      if (!show || extent <= page) continue;
      // gtk draws the bar above the whole canvas, so it shows only while the box's own content is under its thumb
      const double thumb = (offset + page / 2) / extent;
      const double x = rect.x + (horizontal ? rect.width * thumb : rect.width - 4);
      const double y = rect.y + (horizontal ? rect.height - 4 : rect.height * thumb);
      const auto hit = peach_mount_hit_test_in_root(core_, surface_, dialogAt(x, y), x, y);
      show = peach_core_impl::scrollsWith(core_, slot, peach_core_impl::slotOf(core_, hit));
    }
    scrollNode_ = node;
  }
  const auto policy = show ? GTK_POLICY_AUTOMATIC : GTK_POLICY_EXTERNAL;
  gtk_scrolled_window_set_policy(scroller_, policy, policy);
}

}  // namespace peach::linux_host
