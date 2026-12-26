#pragma once

#include <UIAutomation.h>
#include <winrt/Windows.Data.Json.h>
#include <winrt/Microsoft.UI.Xaml.Automation.h>
#include <winrt/Microsoft.UI.Xaml.Controls.h>
#include <winrt/Microsoft.UI.Xaml.Controls.Primitives.h>

#include "../peach_core_focus.h"
#include "../peach_core_dom_text.h"
#include "../mount/PeachMeasurement.h"

#include <functional>
#include <map>
#include <optional>
#include <vector>

namespace peach::windows_host {

class Controls {
  using Element = winrt::Microsoft::UI::Xaml::FrameworkElement;
  using ElementTheme = winrt::Microsoft::UI::Xaml::ElementTheme;
  using Composition = winrt::Microsoft::UI::Composition::Compositor;
  using ContentIsland = winrt::Microsoft::UI::Content::ContentIsland;
  using JsonObject = winrt::Windows::Data::Json::JsonObject;
  using JsonValue = winrt::Windows::Data::Json::JsonValue;
  using XamlIsland = winrt::Microsoft::UI::Xaml::XamlIsland;
  using Grid = winrt::Microsoft::UI::Xaml::Controls::Grid;
  using Canvas = winrt::Microsoft::UI::Xaml::Controls::Canvas;
  using ChildSiteLink = winrt::Microsoft::UI::Content::ChildSiteLink;

  struct Control {
    winrt::hstring kind;
    Element element{nullptr};
    Grid slot{nullptr};
    winrt::Microsoft::UI::Composition::ContainerVisual placement{nullptr};
    ChildSiteLink link{nullptr};
    XamlIsland island{nullptr};
    std::optional<peach_core_scene::ControlPlacement> geometry;
    bool visible() const { return geometry && geometry->opacity > 0; }
    uint32_t eventCount = 0;
    bool updating = false, composing = false, focused = false;
    // a web view's latest spec, what it shows and its document-end script, applied once
    // WebView2 has its core
    JsonObject web{nullptr};
    winrt::hstring shown, script, scriptId;
    bool webReady = false;
  };

 public:
  using Emit = std::function<void(peach_node, std::string_view, const JsonObject&)>;

  void attach(const Composition& compositor, const ContentIsland& island,
      const winrt::Microsoft::UI::Composition::ContainerVisual& root,
      const Canvas& menuLayer, const ChildSiteLink& menuLink, Emit emit);

  void configure(peach_node node, const winrt::hstring& kind, const JsonObject& props);
  void theme(ElementTheme theme);
  winrt::Windows::Foundation::Size measure(peach_node node);
  void remove(peach_node node);
  void layout(peach_core* core, peach_surface surface, float scale);
  void focus(peach_node node, bool focused);
  void command(peach_node node, std::string_view command, const winrt::Windows::Data::Json::JsonArray& args);
  bool contains(peach_node node) const { return controls_.contains(node); }
  void editorKey(peach_node node, peach_key_event& event) const {
    const auto field = controls_.find(node);
    if (field == controls_.end()) return;
    const auto& control = field->second;
    if (control.kind != L"text" && control.kind != L"password") return;
    event.modifiers |= PEACH_KEY_HOST_TEXT;
    event.composing = control.composing;
  }
  winrt::com_ptr<IRawElementProviderFragmentRoot> automationProvider(peach_node) const;
  std::vector<winrt::com_ptr<IRawElementProviderFragmentRoot>> automationProviders() const;
  void close() {
    while (!controls_.empty()) remove(controls_.begin()->first);
    core_ = nullptr;
  }

 private:
  void send(peach_node node, std::string_view name, const JsonObject& properties) {
    emit_(node, name, properties);
  }
  Element create(peach_node node, Control& control);
  void startWebView(peach_node node, Control& control);
  void showWebView(peach_node node, Control& control);
  void installFocusNavigation(const ChildSiteLink& link);
  void textChanged(peach_node node, const winrt::hstring& value);
  void composition(peach_node node, peach_dom_edit_kind phase, const winrt::hstring& text, int start, int length);

  Composition compositor_{nullptr};
  ContentIsland island_{nullptr};
  winrt::Microsoft::UI::Composition::ContainerVisual root_{nullptr};
  Canvas menuLayer_{nullptr};
  ElementTheme theme_ = ElementTheme::Default;
  ChildSiteLink menuLink_{nullptr};
  std::map<peach_node, Control> controls_;
  Emit emit_;
  peach_core* core_ = nullptr;
  peach_surface surface_ = 0;
  float scale_ = 0;
};

}  // namespace peach::windows_host
