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
#include <winrt/Microsoft.UI.Xaml.Automation.Peers.h>
#include <winrt/Microsoft.UI.Xaml.Controls.h>
#include <winrt/Microsoft.Web.WebView2.Core.h>
#include <winrt/Microsoft.UI.Xaml.Input.h>
#include <winrt/Microsoft.UI.Xaml.Media.h>

#include "Controls.h"
#include "../../native/core/utf.h"
#include "../peach_core_mount.h"

#include <algorithm>
#include <limits>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace peach::windows_host {
using namespace winrt;
using namespace Microsoft::UI;
using namespace Microsoft::UI::Xaml;
using namespace Microsoft::UI::Xaml::Controls;
namespace islandInput = Microsoft::UI::Input;
namespace xamlInput = Microsoft::UI::Xaml::Input;

// a TextBox keeps each line break as \r, and the page holds \n
static hstring textOf(const TextBox& field) {
  std::wstring text(field.Text());
  std::replace(text.begin(), text.end(), L'\r', L'\n');
  return hstring(text);
}

static void configureKeyboard(const auto& field, const Windows::Data::Json::JsonObject& props, bool secure) {
  using Name = xamlInput::InputScopeNameValue;
  field.PreventKeyboardDisplayOnProgrammaticFocus(!props.GetNamedBoolean(L"showSoftInputOnFocus", true));
  const auto keyboard = props.GetNamedString(L"keyboardType", L"");
  Name name = Name::Default;
  if (secure) name = keyboard == L"number-pad" ? Name::NumericPin : Name::Password;
  else if (keyboard == L"number-pad") name = Name::Digits;
  else if (keyboard == L"decimal-pad" || keyboard == L"numeric") name = Name::Number;
  else if (keyboard == L"phone-pad") name = Name::TelephoneNumber;
  else if (keyboard == L"email-address") name = Name::EmailSmtpAddress;
  else if (keyboard == L"url") name = Name::Url;
  else if (keyboard == L"web-search") name = Name::Search;
  const auto current = field.InputScope();
  if (current && current.Names().Size() && current.Names().GetAt(0).NameValue() == name) return;
  if (name == Name::Default) {
    if (current) field.InputScope(nullptr);
    return;
  }
  xamlInput::InputScope scope;
  scope.Names().Append(xamlInput::InputScopeName(name));
  field.InputScope(scope);
}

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
  const auto submit = [this, node](const Windows::Foundation::IInspectable& sender,
                                    const xamlInput::KeyRoutedEventArgs& args) {
    if (args.Key() != Windows::System::VirtualKey::Enter) return;
    const auto found = controls_.find(node);
    if (found == controls_.end() || found->second.composing) return;
    if (const auto text = sender.try_as<TextBox>(); text && text.AcceptsReturn()) return;
    send(node, "submitEditing", {});
    args.Handled(true);
  };
  if (control.kind == L"text") {
    TextBox text;
    text.TextChanging([this, node](const TextBox& sender, const auto&) { textChanged(node, textOf(sender)); });
    text.TextCompositionStarted([this, node](const auto&, const auto&) {
      const auto found = controls_.find(node);
      if (found == controls_.end()) return;
      found->second.composing = true;
      if (core_) peach_dom_text_composition(core_, node, PEACH_DOM_COMPOSITION_START, nullptr, 0);
    });
    text.TextCompositionChanged([this, node](const TextBox& sender, const auto& args) {
      composition(node, PEACH_DOM_COMPOSITION_UPDATE, textOf(sender), args.StartIndex(), args.Length());
    });
    text.TextCompositionEnded([this, node](const TextBox& sender, const auto& args) {
      const auto found = controls_.find(node);
      if (found == controls_.end()) return;
      found->second.composing = false;
      const auto value = textOf(sender);
      const auto length = found->second.zeroLimit ? 0 : args.Length();
      textChanged(node, value);
      composition(node, PEACH_DOM_COMPOSITION_END, value, args.StartIndex(), length);
    });
    text.SelectionChanged([this, node](const auto& sender, const auto&) {
      const auto found = controls_.find(node);
      if (found == controls_.end() || found->second.updating) return;
      const auto text = sender.template as<TextBox>();
      JsonObject selection, event;
      selection.SetNamedValue(L"start", JsonValue::CreateNumberValue(text.SelectionStart()));
      selection.SetNamedValue(L"end", JsonValue::CreateNumberValue(text.SelectionStart() + text.SelectionLength()));
      event.SetNamedValue(L"selection", selection);
      send(node, "selectionChange", event);
    });
    text.KeyDown(submit);
    return text;
  }
  if (control.kind == L"password") {
    PasswordBox password;
    password.PasswordChanged([this, node](const auto& sender, const auto&) {
      textChanged(node, sender.template as<PasswordBox>().Password());
    });
    password.KeyDown(submit);
    return password;
  }
  if (control.kind == L"button") {
    Button button;
    button.Content(TextBlock());
    button.HorizontalAlignment(HorizontalAlignment::Stretch);
    button.Click([this, node](const auto&, const auto&) { send(node, "press", {}); });
    return button;
  }
  if (control.kind == L"checkbox") return CheckBox();
  if (control.kind == L"radio") return RadioButton();
  if (control.kind == L"toggle") {
    ToggleSwitch toggle;
    toggle.Toggled([this, node](const auto& sender, const auto&) {
      const auto found = controls_.find(node);
      if (found == controls_.end() || found->second.updating) return;
      JsonObject event;
      event.SetNamedValue(L"value", JsonValue::CreateBooleanValue(sender.template as<ToggleSwitch>().IsOn()));
      send(node, "toggle", event);
    });
    return toggle;
  }
  if (control.kind == L"scroll") {
    ScrollViewer scroll;
    scroll.VerticalScrollBarVisibility(ScrollBarVisibility::Auto);
    scroll.Content(TextBlock());
    scroll.ViewChanged([this, node](const auto& sender, const auto&) {
      const auto scroll = sender.template as<ScrollViewer>();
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

fire_and_forget Controls::startWebView(peach_node node, WebView2 view, std::weak_ptr<WebPage> pending) {
  auto emit = [this, node, pending](std::string_view name, const JsonObject& event) {
    if (!pending.expired()) send(node, name, event);
  };
  try {
    view.DefaultBackgroundColor(Windows::UI::Color{0, 0, 0, 0});
    co_await view.EnsureCoreWebView2Async();
    if (pending.expired()) co_return;
    const auto web = view.CoreWebView2();
    if (pending.lock()->spec.GetNamedBoolean(L"frame", false)) {
      web.NavigationCompleted([emit](const auto&, const auto& args) {
        if (args.IsSuccess()) emit("iframeLoad", {});
      });
    } else {
      web.WebMessageReceived([emit](const auto&, const auto& message) {
        JsonObject event;
        event.SetNamedValue(L"data", JsonValue::CreateStringValue(message.TryGetWebMessageAsString()));
        emit("onMessage", event);
      });
      web.NavigationStarting([emit](const CoreWebView& web, const auto&) {
        emit("onLoadingStart", navigation(web));
      });
      web.NavigationCompleted([emit](const CoreWebView& web, const auto& args) {
        if (!args.IsSuccess()) {
          JsonObject event;
          event.SetNamedValue(L"description", JsonValue::CreateStringValue(
              L"navigation failed with WebView2 status " + to_hstring(int32_t(args.WebErrorStatus()))));
          emit("onLoadingError", event);
          return;
        }
        if (const auto status = args.HttpStatusCode(); status >= 400) {
          JsonObject event;
          event.SetNamedValue(L"statusCode", JsonValue::CreateNumberValue(status));
          emit("onHttpError", event);
        }
        emit("onLoadingFinish", navigation(web));
      });
      web.ProcessFailed([emit](const auto&, const auto&) {
        emit("onContentProcessDidTerminate", {});
      });
      web.DOMContentLoaded([pending](const CoreWebView& web, const auto&) {
        if (const auto page = pending.lock()) {
          const auto script = page->spec.GetNamedString(L"injectedJavaScript", L"");
          if (!script.empty()) web.ExecuteScriptAsync(L"(() => {\n" + script + L"\n})()");
        }
      });
      // WebView2 only guarantees the bridge on navigations started after registration.
      co_await web.AddScriptToExecuteOnDocumentCreatedAsync(webViewBridge);
    }
    if (const auto page = pending.lock()) {
      page->ready = true;
      showWebView(view, *page);
    }
  } catch (const hresult_error& error) {
    JsonObject event;
    event.SetNamedValue(L"description", JsonValue::CreateStringValue(error.message()));
    emit("onLoadingError", event);
  }
}

namespace {
std::wstring escapeHtmlAttr(std::wstring_view text) {
  std::wstring out;
  out.reserve(text.size());
  for (wchar_t ch : text) {
    switch (ch) {
      case L'&': out += L"&amp;"; break;
      case L'"': out += L"&quot;"; break;
      case L'<': out += L"&lt;"; break;
      case L'>': out += L"&gt;"; break;
      default: out.push_back(ch); break;
    }
  }
  return out;
}

bool startsWithAsciiIcase(std::wstring_view text, size_t offset, std::wstring_view prefix) {
  if (offset + prefix.size() > text.size()) return false;
  for (size_t i = 0; i < prefix.size(); ++i) {
    wchar_t a = text[offset + i];
    if (a >= L'A' && a <= L'Z') a = static_cast<wchar_t>(a - L'A' + L'a');
    if (a != prefix[i]) return false;
  }
  return true;
}

bool isHtmlSpace(wchar_t ch) {
  return ch == L' ' || ch == L'\t' || ch == L'\r' || ch == L'\n' || ch == L'\f';
}

size_t findTagEnd(std::wstring_view html, size_t pos) {
  wchar_t quote = 0;
  for (size_t i = pos; i < html.size(); ++i) {
    const wchar_t ch = html[i];
    if (quote) {
      if (ch == quote) quote = 0;
      continue;
    }
    if (ch == L'"' || ch == L'\'') quote = ch;
    else if (ch == L'>') return i;
  }
  return std::wstring_view::npos;
}

void skipSpaceAndComments(std::wstring_view html, size_t& pos) {
  while (pos < html.size()) {
    while (pos < html.size() && isHtmlSpace(html[pos])) ++pos;
    if (!startsWithAsciiIcase(html, pos, L"<!--")) break;
    const auto end = html.find(L"-->", pos + 4);
    if (end == std::wstring_view::npos) {
      pos = html.size();
      break;
    }
    pos = end + 3;
  }
}

bool matchesTagName(std::wstring_view html, size_t pos, std::wstring_view name) {
  if (!startsWithAsciiIcase(html, pos, name)) return false;
  const size_t after = pos + name.size();
  return after < html.size() && (html[after] == L'>' || html[after] == L'/' || isHtmlSpace(html[after]));
}

// insert <base> inside a real prolog <head>, or right after <html> / <!DOCTYPE> before content
std::wstring injectBaseHref(std::wstring_view html, std::wstring_view base) {
  const std::wstring tag = L"<base href=\"" + escapeHtmlAttr(base) + L"\">";
  size_t pos = (!html.empty() && html[0] == 0xFEFF) ? 1 : 0;
  size_t insertAt = pos;
  skipSpaceAndComments(html, pos);
  if (startsWithAsciiIcase(html, pos, L"<!doctype")) {
    const auto close = findTagEnd(html, pos + 9);
    if (close != std::wstring_view::npos) {
      pos = close + 1;
      insertAt = pos;
      skipSpaceAndComments(html, pos);
    }
  }
  if (matchesTagName(html, pos, L"<html")) {
    const auto close = findTagEnd(html, pos + 5);
    if (close != std::wstring_view::npos) {
      pos = close + 1;
      insertAt = pos;
      skipSpaceAndComments(html, pos);
    }
  }
  if (matchesTagName(html, pos, L"<head")) {
    const auto close = findTagEnd(html, pos + 5);
    if (close != std::wstring_view::npos) insertAt = close + 1;
  }
  return std::wstring(html.substr(0, insertAt)) + tag + std::wstring(html.substr(insertAt));
}
}

void Controls::showWebView(const WebView2& view, WebPage& page) {
  const auto web = view.CoreWebView2();
  const auto source = page.spec.GetNamedObject(L"source", JsonObject());
  const auto uri = source.GetNamedString(L"uri", L"");
  const auto html = source.GetNamedString(L"html", L"");
  const auto base = source.GetNamedString(L"baseUrl", L"");
  // NavigateToString takes no base, so a document's relative links resolve through <base>
  const auto shown = uri.empty()
      ? (base.empty() ? html : hstring(injectBaseHref(std::wstring_view(html), std::wstring_view(base))))
      : uri;
  if (shown == page.shown) return;
  page.shown = shown;
  if (uri.empty()) web.NavigateToString(shown);
  else web.Navigate(uri);
}

void Controls::theme(ElementTheme theme) {
  // a child island does not inherit the render panel's requested theme.
  theme_ = theme;
  for (auto& [_, control] : controls_) control.slot.RequestedTheme(theme);
}

std::pair<Controls::Control&, bool> Controls::mount(peach_node node, const hstring& kind) {
  if (const auto found = controls_.find(node); found != controls_.end() && found->second.kind != kind)
    remove(node);
  auto [it, created] = controls_.try_emplace(node);
  auto& control = it->second;
  if (created) {
    control.kind = kind;
    control.element = create(node, control);
    control.slot = Grid();
    control.slot.RequestedTheme(theme_);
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
    if (kind == L"menu" || kind == L"checkbox" || kind == L"radio") {
      // the flyout needs the window-sized root. passive controls pass taps to its pointer grid.
      menuLayer_.Children().Append(control.slot);
      if (kind != L"menu") {
        control.slot.IsHitTestVisible(false);
        return {control, created};
      }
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
      if (const auto found = controls_.find(node); found != controls_.end()) found->second.focused = true;
      if (core_) peach_focus_set(core_, surface_, node, PEACH_FOCUS_ORIGIN_NATIVE, nullptr);
      send(node, "focus", {});
    });
    control.element.LostFocus([this, node](const auto&, const auto&) {
      if (const auto found = controls_.find(node); found != controls_.end()) found->second.focused = false;
      if (core_ && peach_focus_current(core_, surface_, nullptr) == node)
        peach_focus_set(core_, surface_, PEACH_NODE_NONE, PEACH_FOCUS_ORIGIN_NATIVE, nullptr);
      send(node, "blur", {});
    });
  }
  return {control, created};
}

void Controls::checkable(peach_node node, const peach_container::DomCheckable& field) {
  if (!field.mounted) return remove(node);
  auto [control, created] = mount(node, field.radio ? L"radio" : L"checkbox");
  const auto button = control.element.as<Primitives::ToggleButton>();
  if (created) {
    button.IsTabStop(false);
    button.MinWidth(0);
    button.MinHeight(0);
    Automation::AutomationProperties::SetAccessibilityView(button, Automation::Peers::AccessibilityView::Raw);
  }
  const auto tint = field.tint.type == peach_container::Color::Type::argb
      ? std::optional(field.tint.argb) : std::nullopt;
  if (control.tint != tint) {
    control.tint = tint;
    static constexpr const wchar_t* kCheckKeys[] = {
      L"CheckBoxCheckBackgroundFillChecked",
      L"CheckBoxCheckBackgroundFillCheckedPointerOver",
      L"CheckBoxCheckBackgroundFillCheckedPressed",
      L"CheckBoxCheckBackgroundStrokeChecked",
      L"CheckBoxCheckBackgroundStrokeCheckedPointerOver",
      L"CheckBoxCheckBackgroundStrokeCheckedPressed",
    };
    static constexpr const wchar_t* kRadioKeys[] = {
      L"RadioButtonOuterEllipseCheckedFill",
      L"RadioButtonOuterEllipseCheckedFillPointerOver",
      L"RadioButtonOuterEllipseCheckedFillPressed",
      L"RadioButtonOuterEllipseCheckedStroke",
      L"RadioButtonOuterEllipseCheckedStrokePointerOver",
      L"RadioButtonOuterEllipseCheckedStrokePressed",
    };
    const auto resources = button.Resources();
    const auto apply = [&](const auto& keys) {
      if (tint) {
        const winrt::Microsoft::UI::Xaml::Media::SolidColorBrush brush(winrt::Windows::UI::Color{
            static_cast<uint8_t>(*tint >> 24), static_cast<uint8_t>(*tint >> 16),
            static_cast<uint8_t>(*tint >> 8), static_cast<uint8_t>(*tint)});
        for (const wchar_t* key : keys) resources.Insert(winrt::box_value(winrt::hstring(key)), brush);
      } else {
        for (const wchar_t* key : keys) {
          const auto boxed = winrt::box_value(winrt::hstring(key));
          if (resources.HasKey(boxed)) resources.Remove(boxed);
        }
      }
    };
    if (field.radio) apply(kRadioKeys);
    else apply(kCheckKeys);
    // re-evaluate ThemeResource bindings inside the WinUI control template
    button.RequestedTheme(ElementTheme::Dark);
    button.RequestedTheme(ElementTheme::Light);
    button.RequestedTheme(ElementTheme::Default);
  }
  button.IsEnabled(!field.disabled);
  button.IsChecked(box_value(field.checked).as<winrt::Windows::Foundation::IReference<bool>>());
}

void Controls::configure(peach_node node, const hstring& kind, const JsonObject& props) {
  auto [control, created] = mount(node, kind);
  struct Updating {
    bool& flag;
    ~Updating() { flag = false; }
  } updating{control.updating};
  control.updating = true;
  const auto label = props.GetNamedString(L"label", props.GetNamedString(L"accessibilityLabel", L""));
  Automation::AutomationProperties::SetName(control.element, label);
  const auto enabled = !props.GetNamedBoolean(L"disabled", false);
  auto configureEditor = [&](const auto& editor, hstring current, auto setValue) {
    const auto revision = props.GetNamedNumber(L"domRevision", 0);
    if (std::exchange(control.domRevision, revision) != revision) control.eventCount = 0;
    const auto limit = static_cast<int>(props.GetNamedNumber(L"maxLength", -1));
    editor.MaxLength(std::max(0, limit));
    editor.PlaceholderText(props.GetNamedString(L"placeholder", L""));
    configureKeyboard(editor, props, kind == L"password");
    if (!control.composing && props.GetNamedNumber(L"mostRecentEventCount", 0) >= control.eventCount) {
      const auto value = props.GetNamedString(L"text", L"");
      if (current != value) setValue(value);
      current = value;
    }
    // winui zero means unlimited. dom zero still allows deletion and controlled values.
    if (limit != 0) control.zeroLimit.reset();
    else if (!control.composing || !control.zeroLimit) control.zeroLimit = std::move(current);
  };
  if (kind == L"text") {
    const auto text = control.element.as<TextBox>();
    text.IsEnabled(enabled);
    text.IsReadOnly(!props.GetNamedBoolean(L"editable", true));
    text.IsSpellCheckEnabled(props.GetNamedBoolean(L"spellCheck", props.GetNamedBoolean(L"autoCorrect", true)));
    text.AcceptsReturn(props.GetNamedBoolean(L"multiline", false) && props.GetNamedString(L"submitBehavior", L"") == L"newline");
    text.TextWrapping(props.GetNamedBoolean(L"multiline", false) ? TextWrapping::Wrap : TextWrapping::NoWrap);
    configureEditor(text, textOf(text), [&](const hstring& value) { text.Text(value); });
  } else if (kind == L"password") {
    const auto password = control.element.as<PasswordBox>();
    password.IsEnabled(enabled && props.GetNamedBoolean(L"editable", true));
    configureEditor(password, password.Password(), [&](const hstring& value) { password.Password(value); });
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
    if (created) control.web = std::make_shared<WebPage>();
    control.web->spec = props;
    const auto view = control.element.as<WebView2>();
    if (created) startWebView(node, view, control.web);
    else if (control.web->ready) showWebView(view, *control.web);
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

void Controls::textChanged(peach_node node, hstring value) {
  const auto found = controls_.find(node);
  if (found == controls_.end() || found->second.updating || found->second.composing) return;
  auto& control = found->second;
  if (control.zeroLimit) {
    const std::wstring_view previous = *control.zeroLimit;
    const auto [start, beforeEnd, afterEnd] = peach::utf16Edit(previous, std::wstring_view(value));
    if (afterEnd > start) {
      value = hstring(previous.substr(0, start)) + hstring(previous.substr(beforeEnd));
      control.updating = true;
      if (control.kind == L"password") control.element.as<PasswordBox>().Password(value);
      else {
        const auto text = control.element.as<TextBox>();
        text.Text(value);
        text.Select(start, 0);
      }
      control.updating = false;
    }
    if (value == *control.zeroLimit) return;
    control.zeroLimit = value;
  }
  JsonObject event;
  event.SetNamedValue(L"text", JsonValue::CreateStringValue(value));
  event.SetNamedValue(L"eventCount", JsonValue::CreateNumberValue(++control.eventCount));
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
  const auto measured = control.link && (!control.geometry || control.visible())
      ? control.slot.as<FrameworkElement>() : control.element;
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
  if (control.web) {
    control.web.reset();
    control.element.as<WebView2>().Close();
  }
  if (control.link) control.link.Close();
  if (control.island) control.island.Close();
  if (control.placement) root_.Children().Remove(control.placement);
}

winrt::com_ptr<IRawElementProviderFragmentRoot> Controls::automationProvider(peach_node node) const {
  const auto found = controls_.find(node);
  if (found == controls_.end() || !found->second.visible() || !found->second.interactive()) return nullptr;
  const auto link = found->second.link ? found->second.link : menuLink_;
  return link.AutomationProvider().try_as<IRawElementProviderFragmentRoot>();
}

std::vector<winrt::com_ptr<IRawElementProviderFragmentRoot>> Controls::automationProviders() const {
  std::vector<winrt::com_ptr<IRawElementProviderFragmentRoot>> providers;
  bool hasMenu = false;
  for (const auto& [node, control] : controls_) {
    if (!control.visible() || !control.interactive()) continue;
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
    const auto next = measureControl(core, surface, node);
    if (!next) {
      removed.push_back(node);
      continue;
    }
    if (!scaleChanged && control.geometry == next) continue;
    control.geometry = next;
    control.slot.Visibility(control.visible() ? Visibility::Visible : Visibility::Collapsed);
    if (!control.visible()) continue;
    const auto& frame = next->frame;
    const auto& clip = next->clip;
    control.slot.Opacity(next->opacity);
    if (clip.width < frame.width || clip.height < frame.height) {
      auto bounds = control.slot.Clip();
      if (!bounds) {
        bounds = Microsoft::UI::Xaml::Media::RectangleGeometry();
        control.slot.Clip(bounds);
      }
      bounds.Rect({float(clip.x - frame.x), float(clip.y - frame.y), float(clip.width), float(clip.height)});
    } else {
      control.slot.Clip(nullptr);
    }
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
  // the page answers each focus report with the state it reported; moving focus for it never settles
  if (found == controls_.end() || !found->second.interactive() ||
      found->second.focused == focused) return;
  found->second.focused = focused;
  if (focused) {
    const auto link = found->second.link ? found->second.link : menuLink_;
    const auto navigation = islandInput::InputFocusNavigationHost::GetForSiteLink(link);
    navigation.NavigateFocus(islandInput::FocusNavigationRequest::Create(islandInput::FocusNavigationReason::First));
    found->second.focused = found->second.element.Focus(FocusState::Programmatic);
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
    if (!found->second.web->ready) return;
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
  const auto value = args.GetStringAt(1);
  if (textOf(text) != value) text.Text(value);
  if (control.zeroLimit) control.zeroLimit = value;
  const auto size = int(text.Text().size());
  const auto start = std::clamp(int(args.GetNumberAt(2)), 0, size);
  const auto end = std::clamp(int(args.GetNumberAt(3)), start, size);
  text.Select(start, end - start);
  control.updating = false;
}

}  // namespace peach::windows_host
