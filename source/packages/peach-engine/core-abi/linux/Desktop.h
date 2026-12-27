#pragma once

#include "Accessibility.h"
#include "../../native/core/input/scroll_motion.h"
#include "Controls.h"
#include "Runtime.h"
#include "WaylandTarget.h"
#include "../native/DesktopMetrics.h"
#include "../../native/composite/shader_pass.h"

#include <adwaita.h>

#include <cmath>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace peach::linux_host {

class Desktop;

class DesktopApplication {
 public:
  ~DesktopApplication();
  DesktopApplication() = default;
  DesktopApplication(const DesktopApplication&) = delete;
  DesktopApplication& operator=(const DesktopApplication&) = delete;

  bool open(const char* id, const char* title);
  void close();
  Desktop* find(peach_surface surface) const;
  void add(peach_surface surface, Desktop& desktop);
  void remove(peach_surface surface);
  void armFrame(bool armed);
  void syncFrameClock();
  void detachFrameClock(GtkWidget* canvas);
  void disconnectRuntime();
  const Runtime* runtime = nullptr;
  void resourceReady(peach_resource, std::span<const uint8_t> bytes);
  void ensureSystemFonts(GtkWidget* widget);
  size_t takeActionGroup() { return ++actionGroups_; }
  GtkApplication* gtk() const { return app_ ? GTK_APPLICATION(app_) : nullptr; }
  peach_core* core() const { return core_; }
  const WaylandGlobals& wayland() const { return wayland_; }
  bool remote() const { return g_application_get_is_remote(G_APPLICATION(app_)); }

  std::function<void(peach_resource, std::string_view)> resource;
  std::function<void()> activate;

 private:
  void resourceFrame();

  AdwApplication* app_ = nullptr;
  GtkCssProvider* style_ = nullptr;
  peach_core* core_ = nullptr;
  GCancellable* imageLoads_ = nullptr;
  GThreadPool* imageDecoders_ = nullptr;
  WaylandGlobals wayland_;
  size_t actionGroups_ = 0;
  GtkWidget* tickCanvas_ = nullptr;
  guint tick_ = 0;
  bool frameArmed_ = false;
  std::unordered_map<peach_surface, Desktop*> surfaces_;
  std::unordered_set<std::string> loadedFonts_;
};

class Desktop {
 public:
  using Key = std::function<bool(bool, guint, guint, GdkModifierType)>;
  explicit Desktop(DesktopApplication& app);
  ~Desktop();
  Desktop(const Desktop&) = delete;
  Desktop& operator=(const Desktop&) = delete;

  struct WindowStyle {
    int width = 960, height = 680, minWidth = 0, minHeight = 0;
    bool resizable = true, decorated = true;
    GtkWindow* owner = nullptr;
    bool modal = false;
    // the page reaches the top edge and the window buttons float over its corners
    bool unified = false;
    bool extendTitlebar = false;
  };
  bool open(const char* title, const WindowStyle& style);
  void configure(const WindowStyle& style);
  void present();
  void setTitle(const char* title);
  void setSubtitle(const char* subtitle);
  void setAppearance(std::optional<bool> dark);
  void close();
  void requestFrame();
  double advance(double time);
  peach_status paint(double time);
  bool hasPresented() const { return target_.hasPresented(); }
  bool tap(double x, double y);
  GtkWidget* mappedCanvas() const {
    return running_ && canvas_ && gtk_widget_get_mapped(canvas_) ? canvas_ : nullptr;
  }
  bool configureShader(peach_node node, const char* source, double size);
  void configureIFrame(peach_node node, const std::string& html, const std::string& title);
  void configureWebView(peach_node node, Controls::WebPage page);
  void skinRipple(const char* source, double duration);
  void shaderUniforms(peach_node node, std::span<const uint8_t> data);
  void canvasFrame(peach_node node, uint32_t width, uint32_t height, uint32_t stride,
                   std::span<const uint8_t> pixels, bool bgra, bool opaque);
  desktop::Metrics metrics() const;
  std::optional<graphene_point_t> inputOrigin() const;

  peach_core* core() const { return core_; }
  peach_surface surface() const { return surface_; }
  bool running() const { return running_; }
  GtkWindow* window() const { return window_; }
  struct PresentationSpec {
    peach_node content;
    bool popover, open;
    uint32_t revision, acknowledged;
    int width, height;
    bool manual;
  };
  using PresentationEvent = std::function<bool(peach_node, uint32_t, uint32_t)>;
  void configurePresentation(peach_node anchor, const PresentationSpec& spec);
  void clearPresentation(peach_node anchor);
  struct Command {
    std::string id, label, key;
    int modifiers;
    bool enabled;
    std::optional<bool> checked;
  };
  struct CommandMenu {
    std::string label;
    std::vector<std::string> items;
  };
  void setCommands(const std::vector<Command>& commands, const std::vector<CommandMenu>& menus,
      bool structure);
  bool commandRole(std::string_view role, bool perform);
  // the client's answer to a wheel the core held
  void resolveWheel(uint32_t held, bool prevented);

  std::function<void(const desktop::Metrics&, bool)> windowChanged;
  std::function<void(double)> frame;
  Key key;
  PresentationEvent presentationEvent;
  std::function<bool()> closeRequest;
  std::function<void(std::string_view)> command;
  Controls controls;

 private:
  bool softwareDevice();
  bool mount();
  void queueWindowUpdate();
  void updateWindow();
  void installInput();
  void hover(GtkEventControllerMotion* controller, double x, double y);
  void leave(GtkWidget* canvas);
  void pointer(peach_pointer_phase phase, double x, double y, uint32_t id = 1);
  static bool canvasPoint(GtkWidget* canvas, GdkEvent* event, graphene_point_t* local);
  bool wheel(GdkEvent* event, double x, double y, peach_node popover = PEACH_NODE_NONE);
  void touchScroll(GdkEvent* event);
  void prepareScroll(GdkEvent* event, const graphene_point_t& local);
  void aimScroll(double x, double y, bool horizontal);
  bool dismissTopPresentation(bool popoversOnly);
  void bindPresentations();
  peach_node paintPresentations(double time);
  struct Presentation;

  DesktopApplication& app_;
  GtkWindow* window_ = nullptr;
  guint presentSource_ = 0, windowUpdateSource_ = 0, accessibilitySource_ = 0;
  GtkWidget* canvas_ = nullptr;
  GtkPopoverMenuBar* commandMenu_ = nullptr;
  AdwToolbarView* toolbar_ = nullptr;
  AdwHeaderBar* header_ = nullptr;
  std::vector<GtkWidget*> windowControls_;
  void reportTitlebarArea();
  AdwWindowTitle* headerTitle_ = nullptr;
  std::string commandPrefix_;
  GSimpleActionGroup* commandActions_ = nullptr;
  size_t commandCount_ = 0;
  GtkScrolledWindow* scroller_ = nullptr;
  Accessibility accessibility_;
  WaylandTarget target_;
  struct ShaderLayer {
    gpu::ShaderPass pass;
    uint32_t width = 0, height = 0;
  };
  std::unordered_map<peach_node, ShaderLayer> shaders_;
  std::vector<uint8_t> canvasPixels_;
  std::unordered_map<peach_node, std::shared_ptr<Presentation>> presentations_;
  std::vector<uint32_t> retiredPresentations_;
  uint32_t nextPresentation_ = 2;
  uint64_t presentationOrder_ = 0;
  peach_core* core_ = nullptr;
  peach_surface surface_ = 0;
  peach_node scrollNode_ = 0;
  void updateScrollbars(peach_node node);
  bool scrollGesture_ = false;
  struct Trackpad {
    GtkAdjustment* axis;
    double raw, position;
    input::ScrollTuning tuning;
    input::ScrollMotion motion;
  };
  std::optional<Trackpad> trackpad_;
  struct TouchScroll {
    GdkEventSequence* sequence;
    graphene_point_t start, latest;
    bool canvas, decided;
  };
  std::optional<TouchScroll> touchScroll_;
  struct HeldWheel {
    double x, y, dx, dy;
    peach_node popover;
    bool smooth;
  };
  void applyWheel(const HeldWheel& wheel);
  std::unordered_map<uint32_t, HeldWheel> heldWheels_;
  desktop::Metrics device_{};
  std::optional<bool> appearance_;
  double nextDue_ = NAN;
  bool running_ = false, needsPaint_ = false, pressed_ = false;
  struct Hover {
    double x, y;
    peach_node target;
    uint64_t style;
    GtkWidget* canvas;
  };
  std::optional<Hover> hover_;
  double x_ = 0, y_ = 0;
};

}  // namespace peach::linux_host
