#include "SystemHeaders.h"

#include <winrt/base.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Foundation.Numerics.h>
#include <winrt/Windows.System.h>
#include <winrt/Microsoft.UI.Composition.h>
#include <winrt/Microsoft.UI.Content.h>
#include <winrt/Microsoft.UI.Input.h>
#include <winrt/Microsoft.UI.Xaml.h>
#include <winrt/Microsoft.UI.Xaml.Controls.h>
#include <winrt/Microsoft.Web.WebView2.Core.h>
#include <winrt/Microsoft.UI.Xaml.Input.h>

#include "Controls.h"
#include "../peach_core_mount.h"

#include <algorithm>
#include <limits>
#include <stdexcept>
#include <vector>

namespace peach::windows_host {
using namespace winrt;
using namespace Microsoft::UI;
using namespace Microsoft::UI::Xaml;
using namespace Microsoft::UI::Xaml::Controls;
namespace islandInput = Microsoft::UI::Input;
namespace xamlInput = Microsoft::UI::Xaml::Input;

void Controls::attach(const Composition& compositor, const ContentIsland& island,
    const Microsoft::UI::Composition::ContainerVisual& root, const Canvas& menuLayer,
    const ChildSiteLink& menuLink, Emit emit) {
  compositor_ = compositor;
  island_ = island;
  root_ = root;
  menuLayer_ = menuLayer;
  menuLink_ = menuLink;
  emit_ = std::move(emit);
  installFocusNavigation(menuLink_);
}

void Controls::installFocusNavigation(const ChildSiteLink& link) {
  const auto navigation = islandInput::InputFocusNavigationHost::GetForSiteLink(link);
  navigation.DepartFocusRequested([this](const auto&, const auto& args) {
    const bool moved = islandInput::InputFocusController::GetForIsland(island_).TrySetFocus();
    args.Result(moved ? islandInput::FocusNavigationResult::Moved : islandInput::FocusNavigationResult::NotMoved);
  });
}

Controls::Element Controls::create(peach_node node, Control& control) {
  if (control.kind == L"text") {
    TextBox text;
    text.PreviewKeyDown([](const auto&, const xamlInput::KeyRoutedEventArgs& args) { trace("field-key", unsigned(args.Key())); });
    text.CharacterReceived([](const auto&, const xamlInput::CharacterReceivedRoutedEventArgs& args) { trace("field-char", unsigned(args.Character())); });
    text.TextChanging([](const TextBox& sender, const auto&) { trace("field-text", unsigned(sender.Text().size())); });
    text.GotFocus([](const auto&, const auto&) { trace("field-focus", 1); });
    text.LostFocus([](const auto&, const auto&) { trace("field-focus", 0); });
    text.TextChanging([this, node](const TextBox& sender, const auto&) { textChanged(node, sender.Text()); });
    text.TextCompositionStarted([this, node](const auto&, const auto&) {
      const auto found = controls_.find(node);
      if (found == controls_.end()) return;
      found->second.composing = true;
      if (core_) peach_dom_text_composition(core_, node, PEACH_DOM_COMPOSITION_START, nullptr, 0);
    });
    text.TextCompositionChanged([this, node](const TextBox& sender, const auto& args) {
      composition(node, PEACH_DOM_COMPOSITION_UPDATE, sender.Text(), args.StartIndex(), args.Length());
    });
    text.TextCompositionEnded([this, node](const TextBox& sender, const auto& args) {
      const auto found = controls_.find(node);
      if (found == controls_.end()) return;
      found->second.composing = false;
      const auto value = sender.Text();
      textChanged(node, value);
      composition(node, PEACH_DOM_COMPOSITION_END, value, args.StartIndex(), args.Length());
    });
    text.SelectionChanged([this, node](const auto& sender, const auto&) {
      const auto found = controls_.find(node);
      if (found == controls_.end() || found->second.updating) return;
      const auto text = sender.as<TextBox>();
      JsonObject selection, event;
      selection.SetNamedValue(L"start", JsonValue::CreateNumberValue(text.SelectionStart()));
      selection.SetNamedValue(L"end", JsonValue::CreateNumberValue(text.SelectionStart() + text.SelectionLength()));
      event.SetNamedValue(L"selection", selection);
      send(node, "selectionChange", event);
    });
    text.KeyDown([this, node](const auto& sender, const xamlInput::KeyRoutedEventArgs& args) {
      const auto found = controls_.find(node);
      if (found == controls_.end() || found->second.composing || sender.as<TextBox>().AcceptsReturn() ||
          args.Key() != Windows::System::VirtualKey::Enter) return;
      send(node, "submitEditing", {});
      args.Handled(true);
    });
    return text;
  }
  if (control.kind == L"password") {
    PasswordBox password;
    password.PasswordChanged([this, node](const auto& sender, const auto&) { textChanged(node, sender.as<PasswordBox>().Password()); });
    return password;
  }
  if (control.kind == L"button") {
    Button button;
    button.Content(TextBlock());
    button.HorizontalAlignment(HorizontalAlignment::Stretch);
    button.Click([this, node](const auto&, const auto&) { send(node, "press", {}); });
    return button;
  }
  if (control.kind == L"toggle") {
    ToggleSwitch toggle;
    toggle.Toggled([this, node](const auto& sender, const auto&) {
      const auto found = controls_.find(node);
      if (found == controls_.end() || found->second.updating) return;
      JsonObject event;
      event.SetNamedValue(L"value", JsonValue::CreateBooleanValue(sender.as<ToggleSwitch>().IsOn()));
      send(node, "toggle", event);
    });
    return toggle;
  }
  if (control.kind == L"scroll") {
    ScrollViewer scroll;
    scroll.VerticalScrollBarVisibility(ScrollBarVisibility::Auto);
    scroll.Content(TextBlock());
    scroll.ViewChanged([this, node](const auto& sender, const auto&) {
      const auto scroll = sender.as<ScrollViewer>();
      JsonObject event;
      event.SetNamedValue(L"offset", JsonValue::CreateNumberValue(scroll.VerticalOffset()));
      send(node, "scroll", event);
    });
    return scroll;
  }
  if (control.kind == L"menu") {
    DropDownButton menu;
    menu.Content(TextBlock());
    menu.HorizontalAlignment(HorizontalAlignment::Stretch);
    return menu;
  }
  if (control.kind == L"webView") return WebView2();
  throw std::invalid_argument("unknown WinUI control");
}

namespace {
using CoreWebView = winrt::Microsoft::Web::WebView2::Core::CoreWebView2;

constexpr wchar_t webViewBridge[] =
    L"window.oneWebView = { postMessage: data => window.chrome.webview.postMessage(String(data)) };";

Windows::Data::Json::JsonObject navigation(const CoreWebView& web) {
  Windows::Data::Json::JsonObject state;
  state.SetNamedValue(L"url", Windows::Data::Json::JsonValue::CreateStringValue(web.Source()));
  state.SetNamedValue(L"title", Windows::Data::Json::JsonValue::CreateStringValue(web.DocumentTitle()));
  state.SetNamedValue(L"canGoBack", Windows::Data::Json::JsonValue::CreateBooleanValue(web.CanGoBack()));
  state.SetNamedValue(L"canGoForward", Windows::Data::Json::JsonValue::CreateBooleanValue(web.CanGoForward()));
  return state;
}
}  // namespace

// a WebView (its webView events) or an iframe (frame: one iframeLoad per load)
void Controls::startWebView(peach_node node, Control& control) {
  const auto view = control.element.as<WebView2>();
  view.DefaultBackgroundColor(Windows::UI::Color{0, 0, 0, 0});
  view.CoreWebView2Initialized([this, node](const WebView2& view, const auto& args) {
    const auto found = controls_.find(node);
    if (args.Exception() || found == controls_.end()) return;
    const auto web = view.CoreWebView2();
    const bool frame = found->second.web.GetNamedBoolean(L"frame", false);
    if (frame) {
      web.NavigationCompleted([this, node](const auto&, const auto& args) {
        if (args.IsSuccess()) send(node, "iframeLoad", {});
      });
    } else {
      web.WebMessageReceived([this, node](const auto&, const auto& message) {
        JsonObject event;
        event.SetNamedValue(L"data", JsonValue::CreateStringValue(message.TryGetWebMessageAsString()));
        send(node, "onMessage", event);
      });
      web.NavigationStarting([this, node](const CoreWebView& web, const auto&) {
        send(node, "onLoadingStart", navigation(web));
      });
      web.NavigationCompleted([this, node](const CoreWebView& web, const auto& args) {
        if (!args.IsSuccess()) {
          JsonObject event;
          event.SetNamedValue(L"description", JsonValue::CreateStringValue(
              L"navigation failed with WebView2 status " + to_hstring(int32_t(args.WebErrorStatus()))));
          send(node, "onLoadingError", event);
          return;
        }
        if (const auto status = args.HttpStatusCode(); status >= 400) {
          JsonObject event;
          event.SetNamedValue(L"statusCode", JsonValue::CreateNumberValue(status));
          send(node, "onHttpError", event);
        }
        send(node, "onLoadingFinish", navigation(web));
      });
      web.ProcessFailed([this, node](const auto&, const auto&) {
        send(node, "onContentProcessDidTerminate", {});
      });
      web.AddScriptToExecuteOnDocumentCreatedAsync(webViewBridge);
    }
    found->second.webReady = true;
    showWebView(node, found->second);
  });
  view.EnsureCoreWebView2Async();
}

void Controls::showWebView(peach_node node, Control& control) {
  const auto web = control.element.as<WebView2>().CoreWebView2();
  const auto spec = control.web;
  const auto script = spec.GetNamedString(L"injectedJavaScript", L"");
  if (script != control.script) {
    if (!control.scriptId.empty()) web.RemoveScriptToExecuteOnDocumentCreated(control.scriptId);
    control.script = script;
    control.scriptId = {};
    // injectedJavaScript runs at document end, as on apple and android
    if (!script.empty())
      web.AddScriptToExecuteOnDocumentCreatedAsync(
          L"document.readyState === 'loading' ? addEventListener('DOMContentLoaded', () => {" +
          script + L"\n}) : (() => {" + script + L"\n})()")
          .Completed([this, node](const auto& operation, const auto&) {
            if (const auto found = controls_.find(node); found != controls_.end())
              found->second.scriptId = operation.GetResults();
          });
  }
  const auto source = spec.GetNamedObject(L"source", JsonObject());
  const auto uri = source.GetNamedString(L"uri", L"");
  const auto html = source.GetNamedString(L"html", L"");
  const auto base = source.GetNamedString(L"baseUrl", L"");
  // NavigateToString takes no base, so a document's relative links resolve through <base>
  const auto shown = uri.empty() ? (base.empty() ? L"" : L"<base href=\"" + base + L"\">") + html : uri;
  if (shown == control.shown) return;
  control.shown = shown;
  if (uri.empty()) web.NavigateToString(shown);
  else web.Navigate(uri);
}

void Controls::configure(peach_node node, const hstring& kind, const JsonObject& props) {
  if (const auto found = controls_.find(node); found != controls_.end() && found->second.kind != kind)
    remove(node);
  auto [it, created] = controls_.try_emplace(node);
  trace("configure", unsigned(node));
  auto& control = it->second;
  if (created) {
    control.kind = kind;
    control.element = create(node, control);
    control.slot = Grid();
    control.slot.Children().Append(control.element);
    if (kind == L"button" || kind == L"menu") {
      control.element.Loaded([this, node](const auto&, const auto&) {
        if (!controls_.contains(node)) return;
        const auto size = measure(node);
        JsonObject event;
        event.SetNamedValue(L"width", JsonValue::CreateNumberValue(size.Width));
        event.SetNamedValue(L"height", JsonValue::CreateNumberValue(size.Height));
        send(node, "size", event);
      });
    }
    static const bool inlineText = enabled(L"ONE_TEXT_INLINE");
    if (kind == L"menu" || (inlineText && kind == L"text")) {
      // the menu flyout needs a window-sized xaml root.
      menuLayer_.Children().Append(control.slot);
    } else {
      control.placement = compositor_.CreateContainerVisual();
      control.island = XamlIsland();
      control.island.Content(control.slot);
      root_.Children().InsertAtTop(control.placement);
      control.link = Content::ChildSiteLink::Create(island_, control.placement);
      control.link.AutomationOption(Content::ContentAutomationOptions::FrameworkBased);
      control.link.Connect(control.island.ContentIsland());
      installFocusNavigation(control.link);
    }
    control.element.GotFocus([this, node](const auto&, const auto&) {
      if (core_) peach_focus_set(core_, surface_, node, PEACH_FOCUS_ORIGIN_NATIVE, nullptr);
      send(node, "focus", {});
    });
    control.element.LostFocus([this, node](const auto&, const auto&) {
      if (core_ && peach_focus_current(core_, surface_, nullptr) == node)
        peach_focus_set(core_, surface_, PEACH_NODE_NONE, PEACH_FOCUS_ORIGIN_NATIVE, nullptr);
      send(node, "blur", {});
    });
  }
  struct Updating {
    bool& flag;
    ~Updating() { flag = false; }
  } updating{control.updating};
  control.updating = true;
  const auto label = props.GetNamedString(L"label", props.GetNamedString(L"accessibilityLabel", L""));
  Automation::AutomationProperties::SetName(control.element, label);
  const auto enabled = !props.GetNamedBoolean(L"disabled", false);
  if (kind == L"text") {
    const auto text = control.element.as<TextBox>();
    text.IsReadOnly(!props.GetNamedBoolean(L"editable", true));
    text.AcceptsReturn(props.GetNamedBoolean(L"multiline", false) && props.GetNamedString(L"submitBehavior", L"") == L"newline");
    text.TextWrapping(props.GetNamedBoolean(L"multiline", false) ? TextWrapping::Wrap : TextWrapping::NoWrap);
    text.PlaceholderText(props.GetNamedString(L"placeholder", L""));
    text.MaxLength(static_cast<int>(props.GetNamedNumber(L"maxLength", 0)));
    const auto value = props.GetNamedString(L"text", L"");
    if (!control.composing && props.GetNamedNumber(L"mostRecentEventCount", 0) >= control.eventCount && text.Text() != value)
      text.Text(value);
  } else if (kind == L"password") {
    const auto password = control.element.as<PasswordBox>();
    password.IsEnabled(props.GetNamedBoolean(L"editable", true));
    password.PlaceholderText(props.GetNamedString(L"placeholder", L""));
    const auto value = props.GetNamedString(L"text", L"");
    if (props.GetNamedNumber(L"mostRecentEventCount", 0) >= control.eventCount && password.Password() != value)
      password.Password(value);
  } else if (kind == L"button") {
    const auto button = control.element.as<Button>();
    button.Content().as<TextBlock>().Text(label);
    button.IsEnabled(enabled);
  } else if (kind == L"toggle") {
    const auto toggle = control.element.as<ToggleSwitch>();
    toggle.Header(box_value(label));
    toggle.IsOn(props.GetNamedBoolean(L"value", false));
    toggle.IsEnabled(enabled);
  } else if (kind == L"scroll") {
    const auto scroll = control.element.as<ScrollViewer>();
    scroll.Content().as<TextBlock>().Text(props.GetNamedString(L"text", L""));
  } else if (kind == L"webView") {
    control.web = props;
    if (created) startWebView(node, control);
    else if (control.webReady) showWebView(node, control);
  } else if (kind == L"menu") {
    const auto menu = control.element.as<DropDownButton>();
    menu.Content().as<TextBlock>().Text(label);
    menu.IsEnabled(enabled);
    MenuFlyout flyout;
    flyout.ShouldConstrainToRootBounds(true);
    const auto items = props.GetNamedArray(L"items", Windows::Data::Json::JsonArray());
    for (uint32_t index = 0; index < items.Size(); ++index) {
      MenuFlyoutItem item;
      item.Text(items.GetStringAt(index));
      item.Click([this, node, index](const auto&, const auto&) {
        JsonObject event;
        event.SetNamedValue(L"index", JsonValue::CreateNumberValue(index));
        send(node, "select", event);
      });
      flyout.Items().Append(item);
    }
    menu.Flyout(flyout);
  }
  if (created && props.GetNamedBoolean(L"autoFocus", false)) focus(node, true);
}

void Controls::textChanged(peach_node node, const hstring& value) {
  const auto found = controls_.find(node);
  if (found == controls_.end() || found->second.updating || found->second.composing) return;
  JsonObject event;
  event.SetNamedValue(L"text", JsonValue::CreateStringValue(value));
  event.SetNamedValue(L"eventCount", JsonValue::CreateNumberValue(++found->second.eventCount));
  send(node, "change", event);
}

void Controls::composition(peach_node node, peach_dom_edit_kind phase, const hstring& text, int start, int length) {
  if (!core_) return;
  const auto size = int(text.size());
  start = std::clamp(start, 0, size);
  length = std::clamp(length, 0, size - start);
  const std::vector<uint16_t> data(text.begin() + start, text.begin() + start + length);
  peach_dom_text_composition(core_, node, phase, data.data(), data.size());
}

Windows::Foundation::Size Controls::measure(peach_node node) {
  const auto& control = controls_.at(node);
  control.element.as<Microsoft::UI::Xaml::Controls::Control>().ApplyTemplate();
  const auto measured = control.link ? control.slot.as<FrameworkElement>() : control.element;
  const float infinity = std::numeric_limits<float>::infinity();
  measured.Measure({infinity, infinity});
  const auto size = measured.DesiredSize();
  measured.InvalidateMeasure();
  return size;
}

void Controls::remove(peach_node node) {
  const auto found = controls_.find(node);
  if (found == controls_.end()) return;
  auto control = std::move(found->second);
  controls_.erase(found);
  if (!control.link) {
    uint32_t index = 0;
    const auto children = menuLayer_.Children();
    if (children.IndexOf(control.slot, index)) children.RemoveAt(index);
    return;
  }
  if (control.link) control.link.Close();
  if (control.island) control.island.Close();
  if (control.placement) root_.Children().Remove(control.placement);
}

winrt::com_ptr<IRawElementProviderFragmentRoot> Controls::automationProvider(peach_node node) const {
  const auto found = controls_.find(node);
  if (found == controls_.end()) return nullptr;
  const auto link = found->second.link ? found->second.link : menuLink_;
  return link.AutomationProvider().try_as<IRawElementProviderFragmentRoot>();
}

std::vector<winrt::com_ptr<IRawElementProviderFragmentRoot>> Controls::automationProviders() const {
  std::vector<winrt::com_ptr<IRawElementProviderFragmentRoot>> providers;
  bool hasMenu = false;
  for (const auto& [node, control] : controls_) {
    if (!control.frame || control.frame->width <= 0 || control.frame->height <= 0) continue;
    if (!control.link) {
      hasMenu = true;
      continue;
    }
    if (auto provider = control.link.AutomationProvider().try_as<IRawElementProviderFragmentRoot>())
      providers.push_back(std::move(provider));
  }
  if (hasMenu) {
    if (auto provider = menuLink_.AutomationProvider().try_as<IRawElementProviderFragmentRoot>())
      providers.push_back(std::move(provider));
  }
  return providers;
}

void Controls::layout(peach_core* core, peach_surface surface, float scale) {
  core_ = core;
  surface_ = surface;
  const bool scaleChanged = scale_ != scale;
  scale_ = scale;
  std::vector<peach_node> removed;
  for (auto& [node, control] : controls_) {
    peach_rect frame{};
    if (peach_node_bounding_client_rect(core, node, &frame) != PEACH_OK) {
      removed.push_back(node);
      continue;
    }
    if (!scaleChanged && control.frame && control.frame->x == frame.x && control.frame->y == frame.y &&
        control.frame->width == frame.width && control.frame->height == frame.height) continue;
    control.frame = frame;
    if (!control.link) {
      Canvas::SetLeft(control.slot, frame.x);
      Canvas::SetTop(control.slot, frame.y);
      control.slot.Width(frame.width);
      control.slot.Height(frame.height);
      continue;
    }
    control.placement.Offset({float(frame.x * scale), float(frame.y * scale), 0});
    control.placement.Size({float(frame.width * scale), float(frame.height * scale)});
    control.link.ActualSize({float(frame.width), float(frame.height)});
    control.link.LocalToParentTransformMatrix(Windows::Foundation::Numerics::make_float4x4_translation(
        float(frame.x), float(frame.y), 0));
  }
  for (auto node : removed) remove(node);
}

void Controls::focus(peach_node node, bool focused) {
  const auto found = controls_.find(node);
  if (found == controls_.end()) return;
  if (focused) {
    const auto link = found->second.link ? found->second.link : menuLink_;
    const auto navigation = islandInput::InputFocusNavigationHost::GetForSiteLink(link);
    navigation.NavigateFocus(islandInput::FocusNavigationRequest::Create(islandInput::FocusNavigationReason::First));
    found->second.element.Focus(FocusState::Programmatic);
  } else if (const auto control = found->second.element.try_as<Microsoft::UI::Xaml::Controls::Control>()) {
    if (control.FocusState() != FocusState::Unfocused)
      islandInput::InputFocusController::GetForIsland(island_).TrySetFocus();
  }
}

void Controls::command(peach_node node, std::string_view command, const Windows::Data::Json::JsonArray& args) {
  if (command == "focus" || command == "blur") {
    focus(node, command == "focus");
    return;
  }
  const auto found = controls_.find(node);
  if (found != controls_.end() && found->second.kind == L"webView") {
    if (!found->second.webReady) return;
    const auto web = found->second.element.as<WebView2>().CoreWebView2();
    if (command == "goBack") web.GoBack();
    else if (command == "goForward") web.GoForward();
    else if (command == "reload") web.Reload();
    else if (command == "injectJavaScript" && args.Size() == 1) web.ExecuteScriptAsync(args.GetStringAt(0));
    return;
  }
  if (command != "setTextAndSelection" || args.Size() != 4 || found == controls_.end()) return;
  auto& control = found->second;
  const auto text = control.element.try_as<TextBox>();
  if (!text || control.composing || args.GetNumberAt(0) < control.eventCount) return;
  control.updating = true;
  if (const auto value = args.GetStringAt(1); text.Text() != value) text.Text(value);
  const auto size = int(text.Text().size());
  const auto start = std::clamp(int(args.GetNumberAt(2)), 0, size);
  const auto end = std::clamp(int(args.GetNumberAt(3)), start, size);
  text.Select(start, end - start);
  control.updating = false;
}

}  // namespace peach::windows_host
