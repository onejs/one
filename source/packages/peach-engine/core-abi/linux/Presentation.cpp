#include "Desktop.h"
#include "../gpu/gpu_surface.h"
#include "../peach_core_gesture.h"
#include "../../native/composite/layer_tree.h"

#include <algorithm>
#include <cmath>

namespace peach::linux_host {

struct Desktop::Presentation : std::enable_shared_from_this<Presentation> {
  Desktop& desktop;
  const peach_node anchor;
  const uint32_t id;
  const bool popover;
  const peach_node content;
  GtkWidget* host = nullptr;
  GtkWidget* canvas = nullptr;
  WaylandTarget target;
  bool open = false;
  bool bound = false;
  uint32_t revision = 0, eventCount = 0;
  uint64_t order = 0;
  int width = 0, height = 0, margin = 0;
  bool manual = false;
  std::optional<std::pair<double, double>> press;
  std::optional<std::pair<double, double>> dialogPosition;

  Presentation(Desktop& desktop, peach_node anchor, uint32_t id, const PresentationSpec& spec)
      : desktop(desktop), anchor(anchor), id(id), popover(spec.popover), content(spec.content) {}
  ~Presentation() {
    target.close();
    if (host) gtk_widget_unparent(host);
  }

  void configure(const PresentationSpec& spec) {
    if (revision != spec.revision) {
      revision = spec.revision;
      eventCount = 0;
    }
    if (spec.acknowledged >= eventCount) {
      if (!open && spec.open) order = ++desktop.presentationOrder_;
      open = spec.open;
    }
    width = spec.width;
    height = spec.height;
    manual = spec.manual;
  }

  void dismiss() {
    const auto keepAlive = shared_from_this();
    const uint32_t request = revision;
    if (!open || !desktop.presentationEvent ||
        !desktop.presentationEvent(anchor, request, 0) || !open || request != revision) return;
    open = false;
    desktop.presentationEvent(anchor, revision, ++eventCount);
    desktop.requestFrame();
  }

  void pointer(GtkGestureClick* click, peach_pointer_phase phase, double x, double y) {
    const auto origin = contentOrigin();
    if (!origin || (phase == PEACH_POINTER_UP && !press)) return;
    if (phase == PEACH_POINTER_DOWN) press.emplace(origin->x + x, origin->y + y);
    else press.reset();
    desktop.pointer(phase, origin->x + x, origin->y + y, 1,
        gtk_event_controller_get_current_event(GTK_EVENT_CONTROLLER(click)), content);
  }

  void cancelPress() {
    if (!press) return;
    const auto [x, y] = *press;
    press.reset();
    desktop.pointer(PEACH_POINTER_CANCEL, x, y);
  }

  std::optional<peach_rect> contentOrigin() const {
    peach_rect rect{};
    if (peach_node_bounding_client_rect(desktop.core_, content, &rect) != PEACH_OK) return std::nullopt;
    return rect;
  }

  void create() {
    canvas = gtk_drawing_area_new();
    gtk_widget_set_focusable(canvas, TRUE);
    // gtk maps no window that has nothing to draw, and the core draws this one's content in another surface
    gtk_drawing_area_set_draw_func(GTK_DRAWING_AREA(canvas),
        +[](GtkDrawingArea*, cairo_t*, int, int, gpointer) {}, nullptr, nullptr);
    host = gtk_popover_new();
    gtk_widget_add_css_class(host, "one-core-popover");
    gtk_popover_set_autohide(GTK_POPOVER(host), FALSE);
    gtk_popover_set_position(GTK_POPOVER(host), GTK_POS_BOTTOM);
    gtk_popover_set_has_arrow(GTK_POPOVER(host), FALSE);
    gtk_popover_set_child(GTK_POPOVER(host), canvas);
    // a new place applies with the popover's own next frame, and its content draws in another surface
    g_signal_connect(host, "realize", G_CALLBACK(+[](GtkWidget* host, Presentation*) {
      g_signal_connect_object(gtk_native_get_surface(GTK_NATIVE(host)), "layout",
          G_CALLBACK(+[](GdkSurface*, int, int, GtkWidget* host) { gtk_widget_queue_draw(host); }), host, G_CONNECT_DEFAULT);
    }), this);
    gtk_widget_set_parent(host, desktop.canvas_);
    g_signal_connect(canvas, "map", G_CALLBACK(+[](GtkWidget*, Presentation* self) {
      self->desktop.requestFrame();
    }), this);
    auto* click = gtk_gesture_click_new();
    gtk_gesture_single_set_button(GTK_GESTURE_SINGLE(click), GDK_BUTTON_PRIMARY);
    g_signal_connect(click, "pressed", G_CALLBACK(+[](GtkGestureClick* click, int, double x, double y, Presentation* self) {
      self->pointer(click, PEACH_POINTER_DOWN, x, y);
    }), this);
    g_signal_connect(click, "released", G_CALLBACK(+[](GtkGestureClick* click, int, double x, double y, Presentation* self) {
      self->pointer(click, PEACH_POINTER_UP, x, y);
    }), this);
    g_signal_connect(click, "cancel", G_CALLBACK(+[](GtkGesture*, GdkEventSequence*, Presentation* self) {
      self->cancelPress();
    }), this);
    gtk_widget_add_controller(canvas, GTK_EVENT_CONTROLLER(click));

    auto* context = gtk_gesture_click_new();
    gtk_gesture_single_set_button(GTK_GESTURE_SINGLE(context), GDK_BUTTON_SECONDARY);
    g_signal_connect(context, "pressed", G_CALLBACK(+[](GtkGestureClick*, int, double x, double y, Presentation* self) {
      if (const auto origin = self->contentOrigin())
        peach_mount_context_menu(self->desktop.core_, self->desktop.surface_, self->content,
            origin->x + x, origin->y + y, g_get_monotonic_time() / 1000.0);
    }), this);
    gtk_widget_add_controller(canvas, GTK_EVENT_CONTROLLER(context));

    auto* motion = gtk_event_controller_motion_new();
    const auto move = +[](GtkEventControllerMotion* controller,
        double x, double y, Presentation* self) {
      const auto origin = self->contentOrigin();
      if (!origin) return;
      if (!self->press) return self->desktop.hover(controller, origin->x + x, origin->y + y, self->content);
      self->press.emplace(origin->x + x, origin->y + y);
      self->desktop.pointer(PEACH_POINTER_MOVE, origin->x + x, origin->y + y, 1,
          gtk_event_controller_get_current_event(GTK_EVENT_CONTROLLER(controller)), self->content);
    };
    g_signal_connect(motion, "enter", G_CALLBACK(move), this);
    g_signal_connect(motion, "motion", G_CALLBACK(move), this);
    g_signal_connect(motion, "leave", G_CALLBACK(+[](GtkEventControllerMotion*, Presentation* self) {
      self->desktop.leave(self->canvas);
    }), this);
    gtk_widget_add_controller(canvas, motion);

    auto* scroll = gtk_event_controller_legacy_new();
    gtk_event_controller_set_propagation_phase(scroll, GTK_PHASE_CAPTURE);
    g_signal_connect(scroll, "event", G_CALLBACK(+[](GtkEventControllerLegacy*, GdkEvent* event,
        Presentation* self) -> gboolean {
      graphene_point_t point;
      if (gdk_event_get_event_type(event) != GDK_SCROLL ||
          !Desktop::canvasPoint(self->canvas, event, &point)) return GDK_EVENT_PROPAGATE;
      const auto origin = self->contentOrigin();
      return origin && self->desktop.wheel(event, origin->x + point.x, origin->y + point.y, self->content);
    }), this);
    gtk_widget_add_controller(host, scroll);

    auto* keys = gtk_event_controller_key_new();
    gtk_event_controller_set_propagation_phase(keys, GTK_PHASE_CAPTURE);
    g_signal_connect(keys, "key-pressed", G_CALLBACK(+[](GtkEventControllerKey*, guint symbol, guint code,
        GdkModifierType modifiers, Presentation* self) -> gboolean {
      if (symbol == GDK_KEY_Escape) {
        self->dismiss();
        return TRUE;
      }
      const auto& key = self->desktop.key;
      return key && key(true, symbol, code, modifiers);
    }), this);
    g_signal_connect(keys, "key-released", G_CALLBACK(+[](GtkEventControllerKey*, guint symbol, guint code,
        GdkModifierType modifiers, Presentation* self) {
      if (const auto& key = self->desktop.key) key(false, symbol, code, modifiers);
    }), this);
    gtk_widget_add_controller(host, keys);
  }

  void paintPopover(double time) {
    if (!open || width <= 0 || height <= 0) {
      cancelPress();
      if (host && gtk_widget_get_visible(host)) {
        target.close();
        gtk_popover_popdown(GTK_POPOVER(host));
      }
      return;
    }
    if (!host) create();
    gtk_widget_set_size_request(canvas, width, height);
    // css has resolved side, alignment and offsets. point gtk at the popup's top edge.
    const auto rect = contentOrigin();
    if (!rect) return;
    const GdkRectangle position{int(std::lround(rect->x)), int(std::lround(rect->y)) - 1, width, 1};
    GdkRectangle previous{};
    if (!gtk_popover_get_pointing_to(GTK_POPOVER(host), &previous) ||
        !gdk_rectangle_equal(&position, &previous))
      gtk_popover_set_pointing_to(GTK_POPOVER(host), &position);
    if (!gtk_widget_get_visible(host)) gtk_popover_popup(GTK_POPOVER(host));
    if (!gtk_widget_get_mapped(canvas)) return;
    if (!target.opened() && !target.open(canvas, desktop.app_.wayland(), &desktop.target_)) {
      target.close();
      return;
    }
    auto* surface = gtk_native_get_surface(gtk_widget_get_native(canvas));
    if (target.resize(canvas, gtk_widget_get_width(canvas), gtk_widget_get_height(canvas),
        gdk_surface_get_scale(surface), margin))
      target.present(desktop.core_, desktop.surface_, time, id);
  }

  void placeDialog(bool visible) {
    using namespace peach_composite;
    if (!bound) {
      dialogPosition.reset();
      return;
    }
    if (!visible) {
      if (!dialogPosition) return;
      const double ops[] = {kOpParent, double(id), kNoParent, -1};
      peach_gpu_content_commit(desktop.core_, desktop.surface_, ops, std::size(ops));
      dialogPosition.reset();
      return;
    }
    peach_element_geometry geometry{};
    if (peach_node_read_geometry(desktop.core_, content, &geometry) != PEACH_OK) return;
    const auto& rect = geometry.client_rect;
    const double scale = desktop.device_.scale;
    const std::pair position{(rect.x - margin) * scale, (rect.y - margin) * scale};
    if (dialogPosition == position) return;
    const double ops[] = {kOpParent, double(id), kRootLayer, -1,
        kOpSetRange, double(id), kMatrix + 12, 2, position.first, position.second};
    peach_gpu_content_commit(desktop.core_, desktop.surface_, ops, std::size(ops));
    if (!dialogPosition) gtk_widget_grab_focus(desktop.canvas_);
    dialogPosition = position;
  }
};

Desktop::Desktop(DesktopApplication& app) : app_(app) {}

void Desktop::configurePresentation(peach_node anchor, const PresentationSpec& spec) {
  auto& presentation = presentations_[anchor];
  if (!presentation)
    presentation = std::make_shared<Presentation>(*this, anchor, nextPresentation_++, spec);
  presentation->configure(spec);
  requestFrame();
}

void Desktop::clearPresentation(peach_node anchor) {
  const auto found = presentations_.find(anchor);
  if (found == presentations_.end()) return;
  found->second->open = false;
  retiredPresentations_.push_back(found->second->id);
  presentations_.erase(found);
  requestFrame();
}

bool Desktop::dismissTopPresentation(bool popoversOnly) {
  std::shared_ptr<Presentation> top;
  for (const auto& entry : presentations_) {
    const auto& presentation = entry.second;
    // as in the DOM, only auto popovers close on an outside press or escape
    if ((!popoversOnly || presentation->popover) && !presentation->manual && presentation->open &&
        (!top || presentation->order > top->order))
      top = presentation;
  }
  if (!top) return false;
  top->dismiss();
  return true;
}

void Desktop::bindPresentations() {
  for (const auto id : retiredPresentations_) peach_gpu_content(core_, surface_, id, PEACH_NODE_NONE, 0);
  retiredPresentations_.clear();
  for (const auto& entry : presentations_) {
    auto& presentation = *entry.second;
    if (presentation.bound) presentation.margin = peach_core_gpu::fitContentShadow(core_, surface_, presentation.id);
    // the page never owns a presentation's pixels, including while it is dismissed
    if (presentation.bound || !presentation.open) continue;
    if (peach_gpu_content(core_, surface_, presentation.id, presentation.content, 0) != PEACH_OK) continue;
    using namespace peach_composite;
    const double ops[] = {kOpParent, double(presentation.id), kNoParent, -1};
    peach_gpu_content_commit(core_, surface_, ops, std::size(ops));
    presentation.bound = true;
    presentation.margin = peach_core_gpu::fitContentShadow(core_, surface_, presentation.id);
  }
}

const Desktop::Presentation* Desktop::topDialog() const {
  const Presentation* dialog = nullptr;
  for (const auto& [_, presentation] : presentations_) {
    if (!presentation->popover && presentation->bound && presentation->open &&
        presentation->width > 0 && presentation->height > 0 &&
        (!dialog || presentation->order > dialog->order))
      dialog = presentation.get();
  }
  return dialog;
}

// an open dialog is drawn over the page as a layer of its own, so input asks it first too.
// in the page's own order a positioned element is lifted above the root that holds dialogs
peach_node Desktop::dialogAt(double x, double y) const {
  const auto* dialog = topDialog();
  return dialog && peach_mount_hit_test_in_root(core_, surface_, dialog->content, x, y)
      ? dialog->content : PEACH_NODE_NONE;
}

peach_node Desktop::paintPresentations(double time) {
  const auto* dialog = topDialog();
  for (const auto& [_, presentation] : presentations_) {
    if (presentation->popover) presentation->paintPopover(time);
    else presentation->placeDialog(presentation.get() == dialog);
  }
  return dialog ? dialog->content : PEACH_NODE_NONE;
}

std::vector<peach_node> Desktop::presentationContents() const {
  std::vector<peach_node> contents;
  for (const auto& [_, presentation] : presentations_) contents.push_back(presentation->content);
  return contents;
}

}  // namespace peach::linux_host
