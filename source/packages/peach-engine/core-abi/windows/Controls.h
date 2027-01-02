#pragma once

#include <UIAutomation.h>
#include <winrt/Windows.Data.Json.h>
#include <winrt/Microsoft.UI.Xaml.Automation.h>
#include <winrt/Microsoft.UI.Xaml.Controls.h>
#include <winrt/Microsoft.UI.Xaml.Controls.Primitives.h>

#include "../../native/core/containers/desktop_record.h"
#include "../native/DesktopFieldStyle.h"
#include "../peach_core_focus.h"
#include "../peach_core_dom_text.h"
#include "../mount/PeachMeasurement.h"

#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace peach::windows_host {

struct TranslatedKey {
  uint32_t modifiers = 0;
  std::string translated;
  std::string_view key;
  std::string_view code;
};

bool translateWin32Key(unsigned virtualKey, unsigned scanCode, bool extended, TranslatedKey& out);

class Controls {
  using Element = winrt::Microsoft::UI::Xaml::FrameworkElement;
  using ElementTheme = winrt::Microsoft::UI::Xaml::ElementTheme;
  using ContentIsland = winrt::Microsoft::UI::Content::ContentIsland;
  using JsonObject = winrt::Windows::Data::Json::JsonObject;
  using JsonValue = winrt::Windows::Data::Json::JsonValue;
  using Grid = winrt::Microsoft::UI::Xaml::Controls::Grid;
  using Canvas = winrt::Microsoft::UI::Xaml::Controls::Canvas;
  using ChildSiteLink = winrt::Microsoft::UI::Content::ChildSiteLink;

  using WebView2 = winrt::Microsoft::UI::Xaml::Controls::WebView2;

  struct WebPage {
    JsonObject spec{nullptr};
    winrt::hstring shown;
    bool ready = false;
  };

  struct Option {
    std::string key, label;
    bool disabled;
    bool operator==(const Option&) const = default;
  };

  struct Control {
    winrt::hstring kind;
    Element element{nullptr};
    Grid slot{nullptr};
    std::optional<peach_core_scene::ControlPlacement> geometry;
    bool visible() const { return geometry && geometry->opacity > 0; }
    bool interactive() const { return slot && slot.IsHitTestVisible(); }
    uint32_t eventCount = 0;
    double domRevision = 0;
    int intrinsic = 0;
    std::optional<winrt::hstring> zeroLimit;
    std::optional<uint32_t> tint;
    std::optional<peach::desktop::FieldColor> fgColor;
    std::optional<peach::desktop::FieldColor> onTint, offTint, thumbTint;
    peach::desktop::FieldStyle authoredStyle;
    std::optional<peach::desktop::FieldStyle> appliedStyle;
    std::optional<uint64_t> styleGeneration;
    std::string submitBehavior;
    bool updating = false, composing = false, focused = false;
    std::shared_ptr<WebPage> web;
    std::vector<Option> options;
    int selected = -1;
  };

 public:
  using Emit = std::function<void(peach_node, std::string_view, const JsonObject&)>;

  void attach(const ContentIsland& island, const Canvas& layer, const ChildSiteLink& link, Emit emit);

  void configure(peach_node node, const winrt::hstring& kind, const JsonObject& props);
  void checkable(peach_node node, const peach_container::DomCheckable& field);
  void select(peach_node node, const peach_container::DomSelect& field);
  void theme(ElementTheme theme);
  winrt::Windows::Foundation::Size measure(peach_node node);
  winrt::Windows::Foundation::Size switchSize();
  int intrinsicSize(peach_node node) const {
    const auto found = controls_.find(node);
    return found == controls_.end() ? 0 : found->second.intrinsic;
  }
  bool commandRole(std::string_view role, bool perform);
  void remove(peach_node node);
  void layout(peach_core* core, peach_surface surface);
  void focus(peach_node node, bool focused);
  void testInput(peach_node node, const std::optional<std::string>& value);
  void command(peach_node node, std::string_view command, const winrt::Windows::Data::Json::JsonArray& args);
  bool contains(peach_node node) const {
    const auto found = controls_.find(node);
    return found != controls_.end() && found->second.interactive();
  }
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
  std::pair<Control&, bool> mount(peach_node node, const winrt::hstring& kind);
  Element create(peach_node node, Control& control);
  winrt::fire_and_forget startWebView(peach_node node, WebView2 view, std::weak_ptr<WebPage> pending);
  static void showWebView(const WebView2& view, WebPage& page);
  void updateFieldStyle(peach_core* core, peach_node node, Control& control, uint64_t generation);
  void textChanged(peach_node node, winrt::hstring value);
  void composition(peach_node node, peach_dom_edit_kind phase, const winrt::hstring& text, int start, int length);

  ContentIsland island_{nullptr};
  Canvas layer_{nullptr};
  ElementTheme theme_ = ElementTheme::Default;
  ChildSiteLink link_{nullptr};
  std::map<peach_node, Control> controls_;
  std::optional<winrt::Windows::Foundation::Size> switchSize_;
  Emit emit_;
  peach_core* core_ = nullptr;
  peach_surface surface_ = 0;
};

}  // namespace peach::windows_host
